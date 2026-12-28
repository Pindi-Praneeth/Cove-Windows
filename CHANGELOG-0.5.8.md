# Cove 0.5.8 RC safety review

## Findings reproduced from build 72 source

- Move could record a linked root's children, omit a failed scan or directory creation, copy only the unnamed stream and Zone.Identifier for large files, then delete by path and report success regardless of removal errors.
- Shelf could traverse reparse directories, trust a stored flag or path prefix, and sweep missing references after a partial parse or failed store lock.
- Capture name exhaustion returned an occupied path. A failed recorder startup removed that path even before opening it. Stop reported success before writer finalization. Conversion failure could remove a late competing output, and image export could replace one.
- An integer interpolation endpoint read a missing neighbor. A changed song could leave an old cycle waiting for a null result. Partial thread creation could terminate the process. Trim and shape changes could commit before metadata or exceed a short clip.
- A next page could move authenticated requests to another origin. The host allowed all tray commands across integrity levels.

## Changes and tradeoffs

- Local same-volume Move renames the selected handle. Cross-volume Move scans one selected tree at a time, holds the source and new destination handles, checks writes and metadata, flushes, then deletes by handle in reverse order. Links, ambiguous paths, extra streams, EFS, read-only or multiply linked files and unsupported storage fail closed. Use Explorer for unsupported moves. A failed job can leave copies. Deletion is not transactional. If removal fails check both locations. Folder timestamps and ordinary attributes are attempted. Security descriptors inherit from the destination.
- Shelf requires store ownership. Per-card deletion requires a file identity recorded when Cove created the file this session. Retained histories no longer trigger inferred orphan deletion. Old encrypted blobs and unencrypted virtual drops can stay until explicit reset or a later nonpersistent sweep. An unreadable or noncanonical manifest is preserved for recovery. Review recovery files before reset.
- Exports refuse late collisions. Media writes in unique sibling folders, publishes only after success, and can leave partial files for recovery under .cove- folders. Check disk space after interrupted media work.
- Guard audio endpoints and clip history, join lyric workers on partial startup, invalidate pending lyric changes, restrict page origins, refuse automatic provider redirects and leave command filtering at Windows defaults. Cross-elevation control may require matching integrity levels.

## Review checklist

- [x] Compare affected source blobs with f6f3a9f89f20. Run portable tests for names, interpolation, clips and origins with ASan and UBSan.
- [ ] Require green Windows CI at the reviewed SHA. Includes production --verify-shelf collisions, stream refusal, lock failure, successful forced copy/delete on one volume and link protection where symlink creation is permitted. Check all existing gates and five-minute sampling.
- [ ] Use two disposable Windows volumes to verify Explorer drop, root and nested junctions, ADS, offline media, ACLs, interrupted copies and deletion failure. Inspect sentinel contents and both paths.
- [ ] Use synthetic saved Shelf data for reset, keep changes, concurrent instances, malformed data and recovery. Confirm no unrelated path changes.
- [ ] Record synthetic windows on a GPU with and without audio. Exercise disk-full, failed encoder start and finalization, name collision, recovery and playback. Try rapid lyric changes, short clips and mixed-rate audio with real devices.
- [ ] Check ordinary tray, second launch and integration behavior at intended integrity levels. Verify test-provider paging without live credentials.

Rollback by exiting Cove and extracting the verified 0.5.7 package separately. Keep recovery folders and saved files intact. The old build retains the reported risks. No merge or signing implied.
