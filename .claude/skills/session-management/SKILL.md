---
name: session-management
description: Close the current work session — run checks, push the work, and leave a lean handoff on the relevant GitHub issue or pull request — so the next session has a clear, grounded starting point.
---

# Close a session

Cloud containers are deleted, so a handoff in a local or ignored file is lost.
Put it on GitHub.

1. **Validate.** Run `python tools/verify.py`, plus the `verify` skill for a behavior
   change. Record the results, including what was not run.
2. **Push.** Commit and push the work to its branch.
3. **Hand off.** Post one comment on the issue, or on the pull request if there is
   one. Say what landed, what blocks (with symptoms), and the next area to
   investigate. Cloud sessions support `gh api` but not `gh issue` or `gh pr`:

   ~~~bash
   gh api repos/alondero/automobililamborghini-recomp/issues/<n>/comments -F body=@<file>
   ~~~

4. **Summarize** for the user in 8 lines or fewer: changes, test status, next step.

Ask the user only if the next area is their decision.

## Rules

- **Say how each key claim was measured**, and give a command that checks it again in
  five minutes or less. The next session treats a claim without one as unverified.
- **Name an area, not a plan.** The next session chooses its own first move.
- **For a long investigation, name the cheapest run that confirms the starting
  state,** so nobody trusts instrumentation on a game that is somewhere else.
- **Be specific:** exact file paths and function names.
- Leave out session links, absolute machine paths and ROM data.
