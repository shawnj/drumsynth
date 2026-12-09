# Security policy

## Reporting a vulnerability

Please do not open a public issue for a security problem.

Report it privately through GitHub instead: go to the **Security** tab of this repository and click **Report a vulnerability**. This opens a private advisory that only the maintainer can see. See GitHub's guide to [privately reporting a security vulnerability](https://docs.github.com/en/code-security/security-advisories/guidance-on-reporting-and-writing-information-about-vulnerabilities/privately-reporting-a-security-vulnerability) for details.

Please include:

- The DrumSynth version or commit you tested
- What the problem is and what an attacker could do with it
- Steps or a file (for example a `.drumsynth` project) that reproduces it

You should get a first reply within a week. Once a fix is ready, it ships in a new release and the advisory is published with credit to you, unless you ask not to be named.

## Supported versions

DrumSynth is a small project with no long-term support branches. Fixes go into `main` and the next release, so please test against the latest release or `main` before reporting.

## Scope

Things worth reporting include crashes or memory corruption caused by opening a project file, problems in how the app reads settings or MIDI input, and anything in the build or release workflow that could ship a tampered DMG.

The macOS build is ad-hoc signed, not signed with an Apple Developer ID, and is not notarized. That is a known limitation, described in the README, and not a vulnerability by itself.
