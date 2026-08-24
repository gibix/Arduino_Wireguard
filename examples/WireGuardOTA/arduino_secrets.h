// WiFi credentials
#define SECRET_SSID "your-ssid"
#define SECRET_PASS "your-password"

// WireGuard configuration
// Generate with: wg genkey | tee priv.key | wg pubkey > pub.key
#define WG_LOCAL_IP      "10.0.0.2/24"
#define WG_PRIVATE_KEY   "REPLACE_WITH_DEVICE_PRIVATE_KEY_BASE64="
#define WG_PEER_PUB_KEY  "REPLACE_WITH_SERVER_PUBLIC_KEY_BASE64="
#define WG_ENDPOINT      "your-server-ip:51820"
