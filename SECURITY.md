# Security and responsible reporting

Cove 0.5.30 is an unsigned release candidate. Neither a passing build nor encryption guarantees security. There is no bounty program or guaranteed response time.

## Report privately

Use the repository’s Security → Advisories → Report a vulnerability when private vulnerability reporting is enabled. Do not open public issues containing vulnerability details or sensitive records. If the private reporting option is unavailable, request a secure contact method without disclosing the vulnerability publicly.

Provide:

- Exact version and build commit, affected Windows version, and feature.
- Minimal harmless or synthetic reproduction, expected and actual behavior.
- Sanitized error code / module offset or other non-sensitive evidence.
- Your assessment of impact and a suggested mitigation if available.

Do not send your clipboard history, actual credentials, private URLs, personal files, unredacted settings backups, or full crash dumps unless a separate secure transfer and necessity are established. No exploit is required to report a concern. Avoid testing against anyone else's Windows account or files.

## Security boundaries

- Current-account Windows DPAPI protects persisted Shelf history, long-text blobs and owned clipboard images at rest. It is not protection from malicious code running as the signed-in user. Original linked files are not encrypted by Cove; virtual files and recovery output may be temporarily unencrypted.
- Explicit file operations can perform moves, conversions and exports. Preserve originals and recovery copies when any operation fails. The latest safety work refuses several unsafe file types, path conditions and destination conflicts, but it does not promise transactional deletion or all filesystem features.
- Optional online features may contact their respective services. Clipboard source categorization and link badges are local and do not perform automatic remote webpage requests.
- Screen Time is separately opt-in per launch, estimates app-name totals, and stores local DPAPI-protected daily summaries.
- GitHub Actions builds are verification artifacts; the portable release candidate is unsigned. Obtain it through the official repository, verify its reported SHA-256, and keep Windows protection enabled.

See [0.5.8 RC safety changes](CHANGELOG-0.5.8.md), the detailed [interaction and privacy notes](docs/development-interactions.md), and [current verification status](docs/release-verification.md).
