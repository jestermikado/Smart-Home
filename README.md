⚙️ Features

Temperature & Humidity Control:
Uses a DHT11 sensor to monitor conditions and adjust motor (fan) speed dynamically via PWM.
Motion-Triggered Lighting:
Two PIR sensors detect motion — automatically turning lights on or alerting for security events.
Light Intensity Awareness:
LDR (light sensor) ensures lights only activate in dark environments.
Clap-Based Control:
Double-clap gesture toggles the light ON/OFF via the CLAP input pin.
Night Mode:
User-controllable “night mode” disables automatic lighting and reduces unnecessary power usage.
Real-Time Logging System:
Centralized logtask that receives structured log messages from all tasks for easy debugging and monitoring.

🧩 Modular Task Architecture:

temptask → Reads and queues temperature data
motiontask → Detects movement and queues events
claptask → Detects double-clap gestures
taskcontrol → Central controller (light, fan, and automation logic)
logtask → Prints real-time logs
userinput → Accepts serial commands for runtime configuration
