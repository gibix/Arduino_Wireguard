/*
 * Copyright (c) Arduino s.r.l. and/or its affiliated companies
 *
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */

#include "WireGuard.h"
#include <string.h>

/* Callback for net_if_foreach: find the first VPN virtual interface */
static void iface_find_vpn(struct net_if *iface, void *user_data)
{
	struct net_if **result = (struct net_if **)user_data;

	if (*result != NULL) {
		return; /* already found */
	}

	if (net_if_l2(iface) != &NET_L2_GET_NAME(VIRTUAL_L2)) {
		return;
	}

	if (!(net_virtual_get_iface_capabilities(iface) & VIRTUAL_INTERFACE_VPN)) {
		return;
	}

	*result = iface;
}

struct net_if *WireGuardClass::findVPNInterface()
{
	struct net_if *iface = NULL;
	net_if_foreach(iface_find_vpn, &iface);
	return iface;
}

int WireGuardClass::setPrivateKey(const char *privateKey)
{
	uint8_t priv_key[NET_VIRTUAL_MAX_PUBLIC_KEY_LEN];
	size_t olen = 0;
	int ret;

	ret = base64_decode(priv_key, sizeof(priv_key), &olen,
			    (const uint8_t *)privateKey, strlen(privateKey));
	if (ret == 0 && olen != sizeof(priv_key)) {
		ret = -EINVAL;
	}

	if (ret == 0) {
		struct virtual_interface_req_params params = {};

		params.private_key.data = priv_key;
		params.private_key.len = olen;

		ret = net_mgmt(NET_REQUEST_VIRTUAL_INTERFACE_SET_PRIVATE_KEY,
			       _vpn_iface, &params, sizeof(params));
	}

	memset(priv_key, 0, sizeof(priv_key));
	return ret;
}

int WireGuardClass::addLocalAddress(const char *localIP)
{
	struct net_sockaddr_storage addr_storage = {};
	struct net_sockaddr *paddr = (struct net_sockaddr *)&addr_storage;
	struct net_sockaddr_in mask = {};
	uint8_t mask_len = 0;
	int ret;

	if (net_ipaddr_parse_mask(localIP, strlen(localIP), paddr, &mask_len) == NULL) {
		return -EINVAL;
	}

	if (paddr->sa_family != NET_AF_INET) {
		return -EAFNOSUPPORT;
	}

	ret = net_mask_len_to_netmask(NET_AF_INET, mask_len, (struct net_sockaddr *)&mask);
	if (ret < 0) {
		return ret;
	}

	_local_addr = ((struct net_sockaddr_in *)paddr)->sin_addr;

	if (net_if_ipv4_addr_add(_vpn_iface, &_local_addr, NET_ADDR_MANUAL, 0) == NULL) {
		return -ENOENT;
	}
	_addr_added = true;

	net_if_ipv4_set_netmask_by_addr(_vpn_iface, &_local_addr, &mask.sin_addr);
	return 0;
}

int WireGuardClass::addPeer(const char *remotePubKey, const char *endpoint,
			    const char *allowedIPs, int keepalive)
{
	struct wireguard_peer_config peer_config = {};
	struct net_sockaddr_storage addr_storage = {};
	struct net_sockaddr *paddr = (struct net_sockaddr *)&addr_storage;
	struct net_if *peer_iface = NULL;
	uint8_t mask_len = 0;
	int ret;

	peer_config.public_key = remotePubKey;
	peer_config.keepalive_interval = keepalive;

	/* Endpoint: "ip[:port]" or "[ipv6][:port]", port defaults to 51820 */
	if (!net_ipaddr_parse(endpoint, strlen(endpoint), paddr)) {
		return -EINVAL;
	}

	if (paddr->sa_family == NET_AF_INET) {
		struct net_sockaddr_in *ep4 = (struct net_sockaddr_in *)paddr;

		if (ep4->sin_port == 0) {
			ep4->sin_port = net_htons(WIREGUARD_DEFAULT_PORT);
		}
		memcpy(&peer_config.endpoint_ip, paddr, sizeof(struct net_sockaddr_in));
	} else if (paddr->sa_family == NET_AF_INET6) {
		struct net_sockaddr_in6 *ep6 = (struct net_sockaddr_in6 *)paddr;

		if (ep6->sin6_port == 0) {
			ep6->sin6_port = net_htons(WIREGUARD_DEFAULT_PORT);
		}
		memcpy(&peer_config.endpoint_ip, paddr, sizeof(struct net_sockaddr_in6));
	} else {
		return -EAFNOSUPPORT;
	}

	/* Allowed IPs: comma-separated CIDR list */
	const char *aip = allowedIPs;
	int idx = 0;

	do {
		const char *next = net_ipaddr_parse_mask(aip, strlen(aip), paddr, &mask_len);

		if (next == NULL) {
			return -EINVAL;
		}

		if (idx >= WIREGUARD_MAX_SRC_IPS) {
			return -ENOMEM;
		}

		struct wireguard_allowed_ip *allowed = &peer_config.allowed_ip[idx];

		if (paddr->sa_family == NET_AF_INET) {
			memcpy(&allowed->addr.in_addr,
			       &((struct net_sockaddr_in *)paddr)->sin_addr,
			       sizeof(struct net_in_addr));
		} else if (paddr->sa_family == NET_AF_INET6) {
			memcpy(&allowed->addr.in6_addr,
			       &((struct net_sockaddr_in6 *)paddr)->sin6_addr,
			       sizeof(struct net_in6_addr));
		} else {
			return -EAFNOSUPPORT;
		}

		allowed->addr.family = paddr->sa_family;
		allowed->mask_len = mask_len;
		allowed->is_valid = true;
		idx++;

		aip = next;
	} while (aip != NULL && *aip != '\0');

	ret = wireguard_peer_add(&peer_config, &peer_iface);
	if (ret < 0) {
		return ret;
	}

	_peer_id = ret;
	return 0;
}

int WireGuardClass::begin(const char *localIP, const char *privateKey,
			  const char *remotePubKey, const char *endpoint,
			  const char *allowedIPs, int keepalive)
{
	int ret;

	if (localIP == NULL || privateKey == NULL || remotePubKey == NULL ||
	    endpoint == NULL || allowedIPs == NULL) {
		return -EINVAL;
	}

	/* Restart cleanly if begin() is called twice */
	end();

	_vpn_iface = findVPNInterface();
	if (_vpn_iface == NULL) {
		return -ENODEV;
	}

	ret = setPrivateKey(privateKey);
	if (ret == 0) {
		ret = addLocalAddress(localIP);
	}
	if (ret == 0) {
		ret = addPeer(remotePubKey, endpoint, allowedIPs, keepalive);
	}

	if (ret < 0) {
		end();
	}

	return ret;
}

void WireGuardClass::end()
{
	if (_peer_id >= 0) {
		wireguard_peer_remove(_peer_id);
		_peer_id = -1;
	}

	if (_addr_added) {
		net_if_ipv4_addr_rm(_vpn_iface, &_local_addr);
		_addr_added = false;
	}

	_vpn_iface = NULL;
}

WireGuardClass WireGuard;
