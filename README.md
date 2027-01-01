# Filesystem-ReiserFS

## Offline engineering handbook

The [ReiserFS handbook](docs/ReiserFS.pdf) explores **Packed leaves and item keys**. Its 38 pages include a worked image, annotated source, field tables, I/O traces, recovery exercises and a linked index.

The lab pins the provider source at [ae24fe03ff50](https://github.com/Infiltrator-Projects/Filesystem-ReiserFS/tree/ae24fe03ff509105accc14c4cd18598a906f7caa). It exercises the stated geometry. The project’s qualification limits still apply.

Save the original PDF and extract the attached `workshop.zip`. With the Linux development tools listed in the lab, run these commands from the checkout root using a fresh study directory.

```sh
mkdir study
pdfdetach -save 1 -o study/workshop.zip docs/ReiserFS.pdf
cd study
unzip -q workshop.zip
sh run.sh
python3 construct.py empty
python3 construct.py example
cmp example.img specimen.img
```

The Python constructors use the recorded sector placements for this example. The separate compiled exercise calculates the layout through the formatter. Both work on new regular files without network access. See `START.txt` and `ORIGIN` in the attachment for prerequisites and source revisions.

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

ReiserFS 3.5 and 3.6. Boot and the operating system share one freestanding Common V2 driver.

## 2. On-disk architecture and invariants

Superblock versions, keyed balanced trees, item ordering, tail packing, allocation and journal state determine the native layout. Distinguish packed tails from ordinary indirect data and reject inconsistent keys or unsupported replay states. The implemented profile is limited to clean modern-layout ReiserFS 3.5/3.6 volumes with distributed bitmaps and an internal journal.

## 3. Common V2 implementation and capabilities

The C engine exports only `infiltrator_filesystem_api_v2`. It supports clean modern-layout namespace reads, including packed tails, sparse files and symlinks. Offline writing is limited to the 3.6 profile described below.

## 4. Integrity, mutation, allocation and recovery

The formatter uses 4096-byte blocks, 128 MiB allocation regions up to 2 GiB, R5 name hashes and an 8192-block internal journal. The writer accepts a flat root of up to 32 regular files with short printable ASCII names that fit one directory item. It supports up to 128 runs per file, unpacked indirect data, and at most 160 leaves. New or relocated data goes into free space. Complete metadata after-images, the matching journal descriptor and commit, home blocks and the journal header are separated by flushes. Recovery validates the logged targets, rebuilds the tree and checks every distributed allocation bitmap before installing anything.

Writable mounts require the exclusive durable host and the precise supported tree layout. The driver refuses other trees before writing. No general repair, 3.5 writing, arbitrary external journal replay or mutation of directories, links and packed tails is advertised.

## 5. Build, installation and release

The target installation is `/System/Libraries/Filesystems/ReiserFS.so` and `/System/Resources/Manuals/Filesystems/ReiserFS.pdf`. Build with pinned Common headers under Libraries and run `make check`.

## 6. Qualification and limitations

CI checks mkreiserfs 3.5 and 3.6 images, logical sectors of 512 and 4096 bytes, multi-leaf file writes, four interrupted flushes, corrupted target and bitmap rejection, and independent GRUB payload comparisons and reiserfsck checks. Original system interoperability outside this profile, physical boot and torn sector recovery remain unverified.

## 7. Technical references and provenance

- [Technical reference (PDF)](docs/ReiserFS.pdf) — original-format technical reference as one integrated manual and [PDF stream source](docs/ReiserFS.pdfstreams); not an operational manual.

- [Pinned central source baseline](https://github.com/Infiltrator-Projects/Filesystems/tree/101026021d9088d80b7f0f472d9061f0e2c688a3/native/filesystems/reiserfs)
- [Native design](native/filesystems/reiserfs/DESIGN.md)
- [Migration and qualification plan](MIGRATION_STATUS.md)
- [Earlier compact edition drawing source](docs/ReiserFS.pdfstreams) and [PDF](docs/ReiserFS.pdf)
- [Project philosophy](docs/PHILOSOPHY.md)
- [Common ABI](https://github.com/Infiltrator-Projects/Libraries)

Preserve inherited notices and licences on source extraction; new project-authored code uses GPL-3.0-or-later. The [technical reference](docs/ReiserFS-TECHNICAL-REFERENCE.md) expands original-format research. The PDF preserves both older documents as historical appendices; published runtime and additional qualification are recorded separately. Central code or test results are not evidence of an independent provider.

The offline writer supports rename, removal and resizing of regular root files. Directory entries, object IDs, indirect items and allocation bitmaps are committed through the internal journal. `make check` tests both 512 and 4096 byte host sectors.
