# AI Usage

OpenCode's OpenAI assistant (GPT-6 Luna) was used to read the project PDF,
review the existing homework modules, draft the project modules and tests,
and prepare the project documentation. The implementation reuses the HW1
`bits` library, the HW6 sensor/register and scenario-replay patterns, the HW5
transition-table pattern, and the HW7/HW8 opaque ADT and tree patterns.

The project PDF was extracted with `pypdf` in WSL Ubuntu. The code was built
and tested with GCC and GNU Make in WSL Ubuntu, including AddressSanitizer
and UndefinedBehaviorSanitizer. The model's own tests were also run from
`iom361_r4/`.

One thing the model got wrong: an early comment in the full-queue scenario
said two extra coins would be rejected, but that input actually has six
additional coins after the immediate first coin, so only one is rejected.
The scenario comment was corrected and the trace verifies one rejection.
