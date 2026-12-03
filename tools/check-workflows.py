#!/usr/bin/env python3
"""Check the hardening of the GitHub Actions workflows.

Usage: tools/check-workflows.py [WORKFLOW.yml ...]  (default: .github/workflows/*.yml)

Every workflow must set `permissions: {}`. Every job must state its own permissions and
`timeout-minutes`. Every action must be pinned to a full commit SHA with a version comment,
and every actions/checkout step must set `persist-credentials: false`.
"""

import pathlib
import re
import sys

import yaml

ROOT = pathlib.Path(__file__).resolve().parent.parent
PINNED = re.compile(r"^[\w.-]+/[\w./-]+@[0-9a-f]{40}$")
USES_LINE = re.compile(r"^\s*(?:-\s+)?uses:\s*(\S+)\s*(#.*)?$")
VERSION_COMMENT = re.compile(r"^#\s*v\d+(\.\d+)*\s*$")


def check_uses_lines(path, text):
    """Pins and version comments are checked on the raw lines, since YAML drops comments."""
    errors = []
    for number, line in enumerate(text.splitlines(), 1):
        match = USES_LINE.match(line)
        if not match:
            continue
        action, comment = match.group(1), match.group(2)
        if action.startswith("./"):
            continue
        if not PINNED.match(action):
            errors.append(f"{path}:{number}: {action} is not pinned to a full commit SHA")
        if not comment or not VERSION_COMMENT.match(comment):
            errors.append(f"{path}:{number}: {action} has no version comment such as '# v1.2.3'")
    return errors


def check_job(path, name, job):
    errors = []
    if not isinstance(job.get("permissions"), dict):
        errors.append(f"{path}: job {name} does not state its own permissions")
    if "uses" not in job and "timeout-minutes" not in job:
        errors.append(f"{path}: job {name} has no timeout-minutes")
    for step in job.get("steps") or []:
        action = str(step.get("uses", ""))
        if action.startswith("actions/checkout@"):
            if (step.get("with") or {}).get("persist-credentials") is not False:
                errors.append(f"{path}: job {name} checks out without persist-credentials: false")
    return errors


def check_workflow(path):
    text = path.read_text(encoding="utf-8")
    workflow = yaml.safe_load(text)
    if not isinstance(workflow, dict):
        return [f"{path}: not a workflow mapping"]
    errors = check_uses_lines(path, text)
    if workflow.get("permissions") != {}:
        errors.append(f"{path}: the workflow does not set permissions: {{}}")
    jobs = workflow.get("jobs")
    if not isinstance(jobs, dict) or not jobs:
        errors.append(f"{path}: no jobs")
        return errors
    for name, job in jobs.items():
        errors += check_job(path, name, job)
    return errors


def main(argv):
    paths = [pathlib.Path(arg) for arg in argv] or sorted((ROOT / ".github/workflows").glob("*.yml"))
    if not paths:
        print("No workflows found.", file=sys.stderr)
        return 1
    errors = []
    for path in paths:
        try:
            errors += check_workflow(path)
        except (OSError, yaml.YAMLError) as error:
            errors.append(f"{path}: {error}")
    for error in errors:
        print(error, file=sys.stderr)
    if errors:
        return 1
    print(f"{len(paths)} workflow(s) checked")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
