# Roadmap

The canonical plan is [docs/ROADMAP.md](docs/ROADMAP.md): current implementation,
35 workstreams, proposed 0.x delivery slices, dependencies and acceptance tests.

- [Dependency diagram](docs/ROADMAP.mmd)
- [Research and source coverage](docs/roadmap/RESEARCH.md)
- [Current feature status](docs/COMPARISON.md)

There is no major-release deadline; 0.10.x, 0.11.x and later minors remain valid.

## Proposed delivery order

Use the linked checks to identify gaps first. If the current implementation already passes, record the evidence and skip the change. These proposals carry no release commitment.

1. Map help overrides to the canonical commands workstream. [Checks 1.1 and 1.2](ARCHITECTURE.md#L15-L27)
2. Cover suspended command and Cog lifetimes through registry changes. [Checks 2.1 and 2.2](ARCHITECTURE.md#L29-L41)
3. Demonstrate typed behavior in offline examples before updating the comparison matrix. [Checks 3.1 and 3.2](ARCHITECTURE.md#L43-L55)

## Verification plan

Baseline `531fee2407`. Read the [architecture preamble](ARCHITECTURE.md#system-boundary) and [agent rules](AGENTS.md). These proposed checks track evidence separately from feature delivery. Existing release plans and policies retain their priority.

Start with 1.1. Use its baseline for downstream comparisons. Within each group establish the normal case before the edge case. Record revision, environment, path, input and observed result beside each completed leaf. Keep partial work open and add child IDs without renumbering. Recheck parents after every change.

- [ ] 1.0 Prefix commands — [contract](ARCHITECTURE.md#L15-L19)
  - [ ] 1.1 Register a simple bot and verify default help lists the command once. [Evidence criteria](ARCHITECTURE.md#L21-L23)
  - [ ] 1.2 Override help and confirm only the application handler responds. [Evidence criteria](ARCHITECTURE.md#L25-L27)

- [ ] 2.0 Event lifecycle — [contract](ARCHITECTURE.md#L29-L33)
  - [ ] 2.1 Replay a synthetic event and count one callback per registration. [Evidence criteria](ARCHITECTURE.md#L35-L37)
  - [ ] 2.2 Replay a reconnect around dispatch and check for duplicate subscriptions. [Evidence criteria](ARCHITECTURE.md#L39-L41)

- [ ] 3.0 Transport isolation — [contract](ARCHITECTURE.md#L43-L47)
  - [ ] 3.1 Exercise a successful request through the memory transport. [Evidence criteria](ARCHITECTURE.md#L49-L51)
  - [ ] 3.2 Simulate cancellation and verify completion is delivered once. [Evidence criteria](ARCHITECTURE.md#L53-L55)
