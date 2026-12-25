# CI Artifact Retention Policy

- Use standard GitHub-hosted runners only. No self-hosted or paid larger runners.
- No local-PC builds.
- Test-only Actions artifacts default to 1 day. Defined review exceptions may use 2–3 days, never more than 3.
- This build publishes final packages to Draft Releases only after successful validation; it does not upload intermediate Actions artifacts.
- Do not upload build directories, toolchains, dependency caches, temporary source trees, raw debug dumps, or duplicate packages.
- The janitor deletes only Actions artifacts older than 3 days. It never deletes Releases, assets, branches, tags, caches, source or user data.
- If free Actions usage limits prevent a run, stop and diagnose. Never use paid usage.
