# MicroDeck: Building at the Edge of Software and Hardware

**OpenSesame internship creative project**

This is intentionally a text-based project submission. I chose writing because
it lets me connect the decisions behind a real embedded project to my goals,
the strengths I would bring to an engineering team, and what I find promising
about AI.

## Visual references

The screenshots below show the projects running on the MicroDeck hardware. The
[interactive HTML mockup](MicroDeck_Design_Studio.html) brings the current home
screen, NetWatch pages, and Guitar Hero states together with an asset board and
program-flow diagrams.

### MicroDeck home screen

<img src="Homescreen.png" alt="MicroDeck home screen on the OLED" width="420">

### NetWatch

<img src="NetWatch.png" alt="NetWatch Wi-Fi status screen on the OLED" width="360">

### Guitar Hero

<img src="Guitar Hero.png" alt="Guitar Hero gameplay screen on the OLED" width="280">

## 1. How I see OpenSesame fitting into my career journey

I'm a computer engineering student, and I want to grow into an engineer who can
build useful software across system and product layers. Long term, I am
interested in work where software, infrastructure, and AI come together to
solve practical problems. The role's mix of production software, DevOps and
automation, and AI-powered products fits that direction. I would bring systems
thinking from embedded projects while learning the team's TypeScript and React,
Terraform and AWS, and CI/CD practices. Pair programming is especially
appealing to me because I want to learn how engineers discuss tradeoffs, review
each other's work, and ship reliable changes together. OpenSesame connects that
technical work to learning and work, and I'm interested in products that help
people develop skills they can apply as their roles and tools evolve.

## 2. What strengths and perspectives I would bring

I like breaking a problem into behavior I can observe and verify. Embedded
projects make me account for timing, memory, physical inputs, display space,
and the meaning of the data a device reports. I think about boundaries between
components too: background work should not make an interface unresponsive, and
a metric should be labeled according to what it actually measures. In NetWatch,
Wi-Fi sampling and UDP probes run in a backend worker, while the LVGL-owned UI
task receives snapshots and updates the screen. Its latency value and graph
update in five-frame groups. The probe targets `127.0.0.1`, so I describe it as
local network-stack loopback time rather than router or Internet latency. I
would bring this attention to constraints, clear system boundaries, and
accurate results to engineering projects, along with curiosity and a
willingness to learn the team's production software and cloud stack.

## 3. What I built with AI, and what excites me about AI

### MicroDeck

MicroDeck is a custom embedded operating-system and application framework for a
compact device. Its hardware profile centers on an ESP32-C3, a DS3231 real-time
clock, an SSD1309 128x64 monochrome OLED, and four physical buttons, K1 through
K4. The firmware uses Arduino, FreeRTOS tasks and queues, and LVGL 9. Shared
services cover startup, NVS, clock and battery information, app registration
and lifecycle, button routing, UI message delivery, and light/deep sleep. Apps
share those services but keep their own screens and behavior. The initial
framework layer was built by hand; AI later refined the application flow,
added the runtime, and refactored the existing architecture.

### NetWatch backend

NetWatch keeps Wi-Fi work outside the LVGL UI task. Its backend scans and
connects asynchronously, samples connection state and signal strength, and
sends one local UDP probe at a time. The probe carries a sequence value; the
backend matches the reply and measures elapsed time from send to response with
`millis()`. It publishes a mutex-protected snapshot for the UI. When the app
closes, it stops probing and disconnects Wi-Fi through the backend lifecycle.
This is a network-status and local-latency backend, not a throughput server: its
probe measures the ESP32 network stack and does not travel through the router
or Internet.

### NetWatch

NetWatch is an AI-only application project that makes the device's Wi-Fi state
visible on a tiny display. One page shows the SSID, local IP, Wi-Fi protocol,
signal bars, status, and latency. Another plots signal bars and latency and
shows how long the device has been connected to Wi-Fi. The visible latency
average and chart point update every five UI frames, while the chart maximum
tracks one unit above the highest valid latency. The app demonstrates how
small-screen UI, sampling, asynchronous backend work, and precise measurement
labels can fit into one constrained device.

### Guitar Hero

Guitar Hero is a second AI-only app built on MicroDeck. It turns the four
physical buttons into four rhythm-game lanes. Local song charts schedule notes
that move toward a hit line, and button timing determines judgments, score, and
streak feedback. The app has song and note-speed selection and uses the same
shared launcher, display, and input conventions as NetWatch. It demonstrates a
very different product built with the same hardware and framework.

### My agentic workflow

I start by defining a project goal and turning it into concrete deliverables.
For MicroDeck, that means identifying the hardware and runtime constraints,
then specifying what each app should show or do. I use intentional plan files
as project memory: they retain decisions, requirements, current behavior, and
open validation items so an AI session can resume without silently changing
the scope. This helps keep requirements and deliverables stable across
iterations.

I use agentic coding by delegating work to focused AI workstreams: UI and
visual assets, the Wi-Fi and broadband network backend, and integration with
the MicroDeck framework. Each workstream has a clear goal and deliverables. I
then bring the pieces together and check that they agree on interfaces, data
formats, and the framework's app lifecycle. The current NetWatch backend is a
connectivity and local-latency monitor; it does not provide a bandwidth test.
When compiler diagnostics, serial logs, or observed behavior show a problem, I
use AI to narrow the cause, make a focused revision, and review the result
against the project plan. I carry the same correction through related code and
documentation so that the UI, backend, and framework deliver a consistent
feature.

### What excites me about AI in learning and work

AI can shorten the distance between an idea and a useful prototype, and it may
help people find learning that fits the skills they need next. Building with AI
has made careful engineering more important to me: generated code still needs
clear requirements, understandable architecture, accurate claims, and testing
before it is ready for production. I want to learn how teams apply that
balance to AI-powered products that help people grow at work.
