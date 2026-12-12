# yl-discord.cpp · architecture

Inspected [531fee2407](https://github.com/YoungLionOrganization/yl-discord.cpp/commit/531fee24077d01b23de3c7496c1f8f801dcb0385) on main. Read [agent rules](AGENTS.md) before editing. Use the IDs in the [roadmap](ROADMAP.md#verification-plan) to select the relevant section.

## System boundary

Application bots register commands and receive events through the C++20 client. Network adapters and an in-memory transport support different execution environments.

**Local references** — [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md), [docs/ROADMAP.md](docs/ROADMAP.md), [docs/COMPARISON.md](docs/COMPARISON.md).

**Verification entry point** — Run the offline command tests and python3 scripts/audit_roadmap.py. Check the canonical 35 workstreams before assigning scope.

Each section identifies the implementation or distribution surface and the behavior to preserve. The two checks are acceptance criteria. They do not certify the baseline.

## 1. Prefix commands

[src/commands.cpp](src/commands.cpp) · [examples/class_bot.cpp](examples/class_bot.cpp)

Default help must coexist with application-defined command handlers.

### 1.1 Baseline

Register a simple bot and verify default help lists the command once.

### 1.2 Boundary case

Override help and confirm only the application handler responds.

## 2. Event lifecycle

[src/events.cpp](src/events.cpp) · [src/gateway.cpp](src/gateway.cpp)

Event delivery spans connection lifecycle changes and must preserve handler ownership.

### 2.1 Baseline

Replay a synthetic event and count one callback per registration.

### 2.2 Boundary case

Replay a reconnect around dispatch and check for duplicate subscriptions.

## 3. Transport isolation

[src/memory_transport.cpp](src/memory_transport.cpp) · [src/curl_engine.cpp](src/curl_engine.cpp)

Offline tests need predictable failures without live credentials or network traffic.

### 3.1 Baseline

Exercise a successful request through the memory transport.

### 3.2 Boundary case

Simulate cancellation and verify completion is delivered once.
