# Filesystem-ReiserFS

## Mandatory original operating-system compatibility

**Modern implementation; original filesystem behaviour; complete native compatibility.** This is a binding engineering requirement for this provider, not a claim that qualification is already complete.

- The authoritative target is the original on-disk format and the original operating system(s) for each supported historical version and variant. Use original specifications, manuals, reference implementations and observed original-system behaviour; a modern driver or utility is an independent oracle, not a substitute for the original system.
- Media created or modified by the Common V2 provider must be recognised and usable by the original system, and original-system media must be usable by the provider. Verify bidirectional creation, reading, writing, modification, remounting and native checking/repair wherever applicable. For non-file formats, apply the equivalent native lifecycle and semantics.
- Preserve native signatures, structures, allocation rules, metadata, names, limits, feature flags, ordering, recovery semantics and variant boundaries. Implement every applicable original feature; do not invent unsupported features or silently substitute another format. Default to the original-compatible profile; later legitimate native variants must be explicitly selected where necessary.
- Better algorithms, caching, memory management, indexing, allocation and defragmentation are encouraged only when their externally observable behaviour and resulting media remain fully compatible. No private on-disk journals, reserved-field markers, proprietary extensions or modernised format semantics. Do not consume reserved space contrary to original rules.
- The production implementation remains the canonical Common V2 shared object; no kernel VFS/FUSE, external formatter or alternate production engine may substitute for it. External implementations may be used as independent test oracles only.
- Qualification must include original-system interoperability on genuine hardware or an authentic original OS running in emulation/virtualisation, including both media origins, native limits and variants, and applicable native recovery/maintenance. Record OS/version, geometry, exact source revision, operations, evidence and limitations. Modern-tool exchange, internal tests, packaging, and publication are separate evidence; none alone establishes original-system parity. Never weaken tests or report unsupported operations as successful.
- Treat any discovered incompatibility as a defect, even after a stable release. Keep implementation completion, original-system interoperability and release status distinct; explicitly record unverified scope and do not claim full compatibility before it is demonstrated.


> **Provider format boundary.** ReiserFS 3.5 and 3.6 remain native versions of one provider. The reader recognises their distinct signatures and key formats, including mixed key representations; this does not establish complete support for every legacy layout, journal mode, or native format/mutation operation. Reiser4 is outside this repository's scope.

## 1. Purpose and format scope

ReiserFS, a journaled tree-based filesystem. This repository is the designated independent implementation home for InfiltratorOS. **Independent Common V2 read-only development provider. v0.1.0 runtime release published.**

## 2. On-disk architecture and invariants

Superblock versions, keyed balanced trees, item ordering, tail packing, allocation and journal state determine the native layout. Distinguish packed tails from ordinary indirect data and reject inconsistent keys or unsupported replay states. The implemented profile is limited to clean modern-layout ReiserFS 3.5/3.6 volumes with distributed bitmaps and an internal journal.

## 3. Common V2 implementation and capabilities

The C engine exports only `infiltrator_filesystem_api_v2`, with native CORE probe, mount, unmount, stat, enumeration and read, VOLUME query/label and METADATA mode/readlink. Hosted and import-free AMD64 firmware profiles share this source. Journal replay, relocated or external journals, legacy 8 KiB superblocks, writes and defragmentation are not implemented.

## 4. Integrity, mutation, allocation and recovery

Mutation, formatting, check/repair and DEFRAG map/plan/execute/verify/recover require format-specific allocation and ordering invariants, exclusive writable host access and demonstrated interruption recovery. Until qualified, reject them before writing. Preserve native disk semantics and do not add a kernel or FUSE fallback as an alternative filesystem authority.

## 5. Build, installation and release

The target installation is `/System/Filesystems/REISERFS.so` and `/System/Resources/Documentation/Filesystem-ReiserFS.pdf`. [v0.1.0 runtime release](https://github.com/Infiltrator-Projects/Filesystem-ReiserFS/releases/tag/v0.1.0) is published with the amd64 DEB and native RUN. Published release scope is distinct from subsequent main-branch changes and further qualification. For development, check out the exact Libraries revision pinned in CI and run `make carrier` or `make check`. These targets are not installable releases.

## 6. Qualification and limitations

Independent ReiserFS images, malformed items, invalid key ordering and dirty journals. Compare independent payloads and unchanged-image hashes; inject truncation, corruption and I/O faults. Establish exact-revision ABI, hosted and import-free freestanding qualification, then independently test BOOT and kernel integration. The [first hosted and firmware fixture and sanitizer run](https://github.com/Infiltrator-Projects/Filesystem-ReiserFS/actions/runs/45955661353) passed at revision `fa9da0a9bb8dea45e7b8fca08ed9feae253e4b9a`. It covers mixed key formats, internal tree nodes, packed tails, explicit sparse pointers, symbolic links and malformed tree rejection. Independent-media and signed BOOT qualification must be recorded separately.

## 7. Technical references and provenance

- [Technical reference (PDF)](docs/ReiserFS.pdf) — original-format technical reference as one integrated manual and [PDF stream source](docs/ReiserFS.pdfstreams); not an operational manual.

- [Pinned central source baseline](https://github.com/Infiltrator-Projects/Filesystems/tree/101026021d9088d80b7f0f472d9061f0e2c688a3/native/filesystems/reiserfs)
- [Native design](native/filesystems/reiserfs/DESIGN.md)
- [Migration and qualification plan](MIGRATION_STATUS.md)
- [Original-format reference source](docs/ReiserFS.pdfstreams) and [PDF](docs/ReiserFS.pdf)
- [Project philosophy](docs/PHILOSOPHY.md)
- [Common ABI](https://github.com/Infiltrator-Projects/Libraries)

Preserve inherited notices and licences on source extraction; new project-authored code uses GPL-3.0-or-later. The [technical reference](docs/ReiserFS-TECHNICAL-REFERENCE.md) expands original-format research. The PDF preserves both older documents as historical appendices; published runtime and additional qualification are recorded separately. Central code or test results are not evidence of an independent provider.
