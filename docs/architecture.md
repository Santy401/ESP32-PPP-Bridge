# Architecture

```
┌─────────────────────────────────────────────────────┐
│ Laptop (Arch Linux)                                 │
│   ssh -p 2222 user@192.168.4.1                      │
│   WiFi: ESP32-Bridge (192.168.4.x)                  │
└──────────────┬──────────────────────────────────────┘
               │ WiFi 802.11 b/g/n
               ▼
┌─────────────────────────────────────────────────────┐
│ ESP32-WROOM-32 (D0WD-V3)                            │
│                                                      │
│  ┌─────────────────┐    ┌──────────────────────────┐ │
│  │ WiFi AP          │    │ TCP Proxy (port 2222)     │ │
│  │ 192.168.4.1/24   │    │ → forwards to 192.168.2.2│ │
│  └────────┬────────┘    └──────────┬───────────────┘ │
│           │                        │                  │
│           ▼                        ▼                  │
│  ┌──────────────────────────────────────────────────┐ │
│  │ lwIP PPP (pppos)                                 │ │
│  │ Local: 192.168.2.1  Peer: 192.168.2.2           │ │
│  │ UART0: 115200 baud, 8N1, no flow control        │ │
│  └──────────────────────┬───────────────────────────┘ │
└─────────────────────────┼─────────────────────────────┘
                          │ USB serial (CP210x)
                          ▼
┌─────────────────────────────────────────────────────┐
│ Server (Ubuntu 24.04, Lenovo ThinkCentre M60e Tiny) │
│                                                      │
│  ┌──────────────────────────────────────────────────┐ │
│  │ pppd (peer: esp32)                               │ │
│  │ Local: 192.168.2.2  Peer: 192.168.2.1            │ │
│  │ /etc/ppp/peers/esp32                             │ │
│  │ systemd: ppp-esp32.service (auto-start)          │ │
│  └──────────────────────────────────────────────────┘ │
│                                                       │
│  Services accessible: SSH (22), and any TCP service   │
└─────────────────────────────────────────────────────┘
```

## Data Flow

1. Laptop connects to ESP32 WiFi AP (192.168.4.1), gets IP 192.168.4.x
2. Laptop opens TCP connection to 192.168.4.1:2222
3. ESP32 proxy_acceptor accepts the connection
4. ESP32 proxy_session creates a new TCP connection to 192.168.2.2:22
5. lwIP routes this through the PPP netif → UART → server
6. Server pppd receives the TCP SYN, delivers to SSHd
7. Data flows bidirectionally through the proxy select() loop

## Key Design Decisions

- **Direct UART register access**: Bypasses Serial library for deterministic FIFO control
- **tcpip_callback + direct functions**: Avoids pbuf overhead of pppos_input_tcpip()
- **Socket API for proxy**: Binds to INADDR_ANY (all interfaces), not just WiFi
- **taskYIELD() in TX loop**: Prevents watchdog timeout when UART FIFO is full
- **8-second boot delay**: Gives ESP32 time to boot before pppd starts
