# Working on DeskGlance

## Before anything is written to a real screen

On 2026-12-26 a rehearsal that "only erased the photos" left a real screen without Wi-Fi. Those files were also the original program's own, and it can't start Wi-Fi without them. The plan had listed that as unproven, and the tests used our own firmware in place of the original, so they couldn't fail.

So first write down the answers to these, and show them to the owner **before** asking for a yes:

1. Which bytes change?
2. What reads those bytes, and what does it do without them?
3. How do we know? Name the evidence: that program's own code or data, or a real run. A stand-in, a name, or somebody's notes don't count
4. At exactly which moment does the way back end?
5. What is still unproven?

**If any answer is open, stop.** Don't ask for a yes, and don't call the step safe.

- An "unproven" item blocks the step it belongs to until there is evidence. Never write a hope as the expected result
- "Going back" means the program **and everything it needs** is still there
- A test that uses a stand-in must also check what the real thing depends on
- Say it plainly if a step could leave a screen that only a cable can save

The hardware facts are in [docs/HARDWARE.md](docs/HARDWARE.md).
