# Codex and OpenCode Go swarm rules

## Roles

| Role | Model | Responsibility |
| --- | --- | --- |
| Orchestrator | Current Codex model | Set direction, approve prompts, launch processes, review results and decide when the work is complete. |
| Prompt writer | `opencode-go/deepseek-v4-pro` | Turn Codex's brief and review findings into precise assignments for Flash. |
| All workers | `opencode-go/deepseek-v4.1-flash` | Investigate, implement, test or review within the assigned scope. |

Keep the user's default Codex model and provider unchanged. Only Codex launches
processes for delegation. Pro writes prompts only. Flash workers never delegate.

## When to delegate

- Use OpenCode Go only when the user requests a swarm or OpenCode workers.
  Ordinary requests stay in Codex.
- Split independent work by outcome. Start with two workers when there are
  two independent tasks. Keep tightly coupled changes with one owner.
- Treat OpenCode Go as an external service. Share only authorized project
  context. Never send credentials, private logs or unrelated local changes.
  If the required context cannot be shared, keep that work in Codex.

## Run each round

1. **Codex sets direction.** Read applicable `AGENTS.md` files, check
   `git status --short` and inspect relevant diffs. Preserve existing work.
   Give Pro the user goal, scope boundaries, key project constraints,
   available evidence and measurable acceptance criteria. On later rounds,
   include only remaining gaps, failed checks and behavior to preserve.
2. **Pro writes the assignments.** Ask for one self-contained prompt per
   Flash worker. Each prompt must specify the expected outcome, relevant
   context, allowed files, edit permissions, dependencies, acceptance checks
   and required evidence. Identify which assignments can run in parallel.
   Pro must not edit files, implement fixes or launch workers.
3. **Codex checks the prompts.** Compare each prompt with the original
   request. Return vague, conflicting or overbroad prompts to Pro for
   revision. Give each writable file one owner. Schedule dependent tasks
   after their prerequisites. Pass approved prompts as quoted text, never
   as executable shell code.
4. **Flash executes.** Launch a fresh process per assignment. Run independent
   jobs concurrently and track each result. Use separate build directories
   for concurrent builds. Verify that any worktree includes the required
   starting changes. Require workers to follow project rules, use CodeGraph
   first and report findings, changed files, checks and blockers. Forbid
   commits, pushes, resets, stashes and discarding existing changes.
5. **Codex reviews and repeats.** Inspect the actual diff and check results
   against every acceptance criterion. Reproduce failures and review the
   integrated behavior. If a gap remains, send Pro the specific finding,
   expected result and evidence. Have Pro draft focused correction prompts,
   dispatch them to Flash and review again. Leave accepted work intact.
   Repeat until all criteria pass or a concrete blocker prevents progress.
   If a round repeats a failure, investigate the cause and change the brief
   before retrying.

### Example invocation

Codex supplies the brief and reviews Pro's response before filling in each
worker prompt. Run the second command once per approved assignment.

```sh
opencode run -m opencode-go/deepseek-v4-pro \
  "Follow AGENTS.md and docs/SWARM.md as prompt writer. Return Flash prompts only. Do not edit or delegate. ${brief:?Set the Codex brief}"

opencode run -m opencode-go/deepseek-v4.1-flash \
  "Follow AGENTS.md and docs/SWARM.md as a worker. Do not delegate. ${approved_prompt:?Set the reviewed assignment}"
```

These prompts request role boundaries. Use an enforced read-only environment
when write isolation is required.

## Verification and recovery

- Require a summary of findings, files changed, checks run and unresolved
  issues. Inspect the actual diff against the starting state. Resolve
  overlaps in Codex and reject unrelated edits.
- Never use blanket approval flags or silently substitute another model.
  If authentication fails, stop launching Go processes. Report the error
  without secrets and continue locally where possible. For a failed worker,
  inspect partial edits before reassigning its files.
- Run focused regression checks and run `ctest --output-on-failure -V` from
  the relevant build directory for C changes. Follow the project's remaining
  definition of done. Separate cross-build evidence from runtime verification.
- Summarize the integrated result, checks, worker failures and anything
  still unverified. Never claim a worker succeeded solely because it exited.
