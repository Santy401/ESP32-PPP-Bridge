# ESP32 PPP Bridge

Turn an ESP32 into a **WiFi-to-Serial-PPP bridge** so a laptop can SSH into a server through a USB cable — no Ethernet, no working WiFi card needed on the server.

```
Laptop ──WiFi──> ESP32 ──USB/PPP──> Server
```

## Why

My Lenovo ThinkCentre M60e Tiny has a broken Intel WiFi card (iwlwifi firmware crash). The server has no Ethernet port, no WiFi, and no monitor — it's completely headless. I needed a way to SSH into it without buying extra hardware.

The solution: an ESP32-WROOM-32 with CP210x USB-serial acts as a bridge. The laptop connects to the ESP32's WiFi, and the ESP32 forwards SSH traffic over USB/PPP to the server. No drivers to install on the server, no extra network cards — just a $3 microcontroller and a USB cable.

## Quick Start

### 1. Flash the ESP32

```bash
cd firmware
./build.sh --flash /dev/ttyUSB0
```

Requires Arduino CLI with ESP32 core installed. Flashes at 921600 baud.

### 2. Configure the Server

```bash
cd server
sudo ./install.sh
```

Installs pppd config (`/etc/ppp/peers/esp32`) and systemd service (`ppp-esp32.service`).

### 3. Connect and SSH

```bash
# Connect laptop to the ESP32's WiFi
iwctl station wlan0 connect "ESP32-Bridge" -P "espbridge"

# SSH through the bridge
ssh -p 2222 user@192.168.4.1
```

## Network Topology

| Component | Interface | Address |
|-----------|-----------|---------|
| ESP32 WiFi AP | wlan0_ap | 192.168.4.1/24 |
| Laptop (WiFi client) | wlan0 | 192.168.4.x (DHCP) |
| ESP32 PPP endpoint | ppp | 192.168.2.1/32 |
| Server PPP endpoint | ppp0 | 192.168.2.2/32 |

The ESP32 listens on **port 2222** and forwards TCP connections to **192.168.2.2:22** (server SSH) via the PPP link.

## Repository Structure

```
esp32-ppp-bridge/
├── firmware/
│   ├── esp32_ppp_bridge.ino   # Main ESP32 firmware
│   └── build.sh               # Compile & flash script
├── server/
│   ├── pppd-esp32.conf         # pppd peer configuration
│   ├── ppp-esp32.service       # systemd auto-start service
│   └── install.sh              # One-command server installer
├── docs/
│   └── architecture.md         # System architecture & data flow
└── README.md
```

## How It Works (in 30 seconds)

1. ESP32 boots -> creates WiFi AP + initializes PPP over UART0
2. Server's systemd starts pppd -> establishes PPP link (192.168.2.0/30)
3. ESP32 starts a TCP proxy on port 2222 -> binds to all interfaces
4. Laptop connects to ESP32 WiFi -> SSHes to 192.168.4.1:2222
5. Proxy forwards to 192.168.2.2:22 -> server SSH responds

## Constraints

- **115200 baud** serial link — ~11 KB/s throughput (fine for SSH)
- **nocrtscts** — CP210x bridge doesn't play well with hardware flow control
- **ESP32 as PPP client** — `PPP_SERVER_SUPPORT` not enabled in lwIP config
- **UART0 shared** with bootloader output — boot messages are ignored by pppd HDLC framing

## Troubleshooting

### PPP link not establishing

```bash
sudo journalctl -u ppp-esp32.service -f
```

Look for LCP negotiation. If you see only `sent [LCP ConfReq]` without `rcvd`, the ESP32 might not have booted yet — wait 15s and retry.

### Proxy not accepting connections

```bash
nmap -p 2222 192.168.4.1
```

Port should be open. If not, the ESP32 firmware might have crashed — reflash it.

### Slow SSH

That's the 115200 baud bottleneck. It's usable for terminal work, not for file transfers.

## Technologies

ESP32-WROOM-32, Arduino CLI, pppd, systemd, C++, UART/PPP/TCP proxy

## License

MIT
