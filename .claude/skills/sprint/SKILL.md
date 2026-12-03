---
name: sprint
description: Run one G35 sprint end to end from its brief in docs/g35/sprints (plan, implement, verify, stop at human gates). Only when the user types /sprint NN.
argument-hint: <sprint number, e.g. 03>
disable-model-invocation: true
model: opus
effort: high
---

# Run G35 sprint $0

Current branch: !`git branch --show-current`
Working tree: !`git status --short`

## 1. Load context (read only)
1. Read `docs/g35/progress.md`. Check that every earlier sprint this one depends on is `done`. If one isn't, stop and tell the user which one and why.
2. Open the brief: the single file matching `docs/g35/sprints/sprint-$0-*.md`. If none matches, list the available briefs and stop.
3. Read the brief's "Read first" items, and only those. For large files, grep for the named symbols and read line ranges.
4. AGENTS.md requires the user's explicit agreement before you edit files. If they haven't given it in this session, ask now and wait.

## 2. Plan
- Create a task list that mirrors the brief's numbered tasks. Add a final task: "Verify acceptance criteria".
- If the brief conflicts with the code you found (a renamed symbol, a moved function), say so in two or three lines and propose the smallest adaptation before writing code. Upstream changes often.
- Set `progress.md` → status `in progress` for this sprint.

## 3. Implement
- Work through the tasks in order. Keep each upstream-file hunk small and guarded (`WLED_ENABLE_G35`). Add the AI markers.
- After each task that touches C++, run the cheapest relevant check: host tests, or one env build. Don't save every build for the end.
- If the work outgrows the brief (new files, new design questions, context above ~60%), stop. Record the open question in `progress.md` and propose a split.

## 4. Human gates
When you reach a **HUMAN GATE**:
- Give the human the exact steps, numbered, copied from the brief and adapted to what you built: env name, pin, commands such as `/g35-flash <env> <port>`.
- Say exactly what to look for and what to report.
- Stop and wait. Never assume a gate passed. Record the result in `progress.md` using the human's own words.

## 5. Verify
- Run `/g35-build` (or the subset the brief lists). Show the pass/fail summary.
- Go through the brief's acceptance criteria one by one. For each, give the evidence: a command and its result, or the human's report.
- Then tell the user to run `/sprint-close`, or offer to run it.
