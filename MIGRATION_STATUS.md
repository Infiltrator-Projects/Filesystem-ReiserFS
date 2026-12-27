# ReiserFS qualification

The C engine exports only `infiltrator_filesystem_api_v2`. It supports clean modern-layout namespace reads, including packed tails, sparse files and symlinks. Offline writing is limited to the 3.6 profile described below.

The formatter uses 4096-byte blocks, 128 MiB allocation regions up to 2 GiB, R5 name hashes and an 8192-block internal journal. The writer accepts a flat root of up to 32 regular files with short printable ASCII names that fit one directory item. It supports up to 128 runs per file, unpacked indirect data, and at most 160 leaves. New or relocated data goes into free space. Complete metadata after-images, the matching journal descriptor and commit, home blocks and the journal header are separated by flushes. Recovery validates the logged targets, rebuilds the tree and checks every distributed allocation bitmap before installing anything.

Writable mounts require the exclusive durable host and the precise supported tree layout. The driver refuses other trees before writing. No general repair, 3.5 writing, arbitrary external journal replay or mutation of directories, links and packed tails is advertised.

CI checks mkreiserfs 3.5 and 3.6 images, logical sectors of 512 and 4096 bytes, multi-leaf file writes, four interrupted flushes, corrupted target and bitmap rejection, and independent GRUB payload comparisons and reiserfsck checks. Original system interoperability outside this profile, physical boot and torn sector recovery remain unverified.
