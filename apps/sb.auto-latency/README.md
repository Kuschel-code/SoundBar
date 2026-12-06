# Auto Latency

Test run that finds and suggests the smallest stable buffer per device.

Settings → Devices → Auto Latency: choose a bus and press Start. The device is opened with growing buffers (from the smallest tested buffer, doubling); each step listens for dropouts for the configured time. The first stable size plus the safety margin is suggested; "Apply" sets it for that bus.
