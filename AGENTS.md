# Kiki VPX plugin

- Keep the project lightweight, efficient and easy to maintain.
- Use the simplest practical solution. Question existing assumptions and remove
  unnecessary complexity.
- Prefer existing capabilities over new dependencies and abstractions.
- Avoid speculative features and unnecessary infrastructure.
- **Do not add unsolicited features, safeguards, verification steps or UI copy.**
- Follow VPX and PinMAME conventions for table scripts, inputs and outputs.
- Keep VPX-specific behavior in the plugin and the emulation core reusable by
  other hosts. Keep Gadget and online services optional.
- Use existing table and ROM folders. Avoid copying or extracting files that the
  runtime can read directly.
- Minimize startup work and repeated allocations during input and output
  updates.
