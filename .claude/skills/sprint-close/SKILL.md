---
name: sprint-close
description: Close the current G35 sprint with an independent review, an acceptance check, a progress.md update and a proposed commit. Only when the user types /sprint-close.
disable-model-invocation: true
model: opus
---

# Close the current G35 sprint

Changed files: !`git status --short`
Diff size: !`git diff --stat`

1. **Identify the sprint.** It is the one marked `in progress` in `docs/g35/progress.md`. Re-read its brief's acceptance criteria.
2. **Independent review.** Delegate to the `g35-reviewer` subagent. Give it the sprint number, the brief path and the list of changed files, and ask for blocking and non-blocking findings. Don't summarize your own reasoning to it: it should judge the diff fresh.
3. **Triage findings with the user.** Fix the blocking ones, then re-run the affected builds and tests. For non-blocking ones, list them and let the user choose fix now, defer (add to Open questions), or ignore.
4. **Acceptance table.** For each criterion, mark ✅ verified (with the evidence), ⚠️ partially verified (state what's missing), or ❌ not met. Don't use "verified" for anything that was only reasoned about.
5. **Update `docs/g35/progress.md`:**
   - the status row: `done` only if every criterion is ✅; otherwise `in progress` or `waiting on human gate`, with the reason
   - the closed date
   - any hardware findings or decisions
   - a new session-log entry (template at the bottom of the file): Did / Verified / Not verified / Next
6. **Propose a commit.** Show `git diff --stat`, then propose a message:
   ```
   G35 sprint NN: <imperative summary>

   <2–4 lines: what changed and why>
   Verified: <builds/tests/gates>
   Not verified: <anything>

   Co-authored-by: <model name/version> (Claude Code) <noreply@anthropic.com>
   ```
   Your harness may add a co-author trailer automatically. AGENTS.md says not to duplicate it, so check before adding one. Run `git add` / `git commit` only after the user says yes. Never push unless asked.
7. Tell the user which sprint is next and whether it needs hardware.
