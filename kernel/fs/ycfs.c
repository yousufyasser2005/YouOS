/*
 * ycfs.c — YCFS core driver (Phase 1: read-only)
 *
 * Directories are just files whose data is a stream of 64-byte
 * ycfs_dirent_t records — this is what gives real nested directory
 * trees, unlike FAT16's flat root. Free-space bitmaps and a self-
 * describing superblock (all layout offsets stored on-disk) mean the
 * driver never hardcodes geometry beyond what mkycfs.py wrote there.
 */

#include <kernel/sync.h>
#include <kernel/ycfs.h>
#include <kernel/fsapi.h>
#include <kernel/session.h>
#include <kernel/ata.h>
#include <kernel/vga.h>
#include <kernel/rtc.h>
#include <kernel/fstime.h>

static ycfs_superblock_t sb;
static int initialized = 0;
static void ycfs_journal_replay(void);
static ycfs_recovery_t rec_info;
static void ycfs_recover(void);
static int rec_repaired(void);
static int write_superblock(void);
static int clear_dirent(uint32_t dir_inode, const char* name);

#define SECTORS_PER_BLOCK (YCFS_BLOCK_SIZE / 512)
#define RDRUN_BLOCKS 31          /* blocks per read command: 31 * 8 = 248 sectors (an ATA command moves at most 255) */

/* Pointers per pointer-block, and bits per bitmap block. */
#define PPB          (YCFS_BLOCK_SIZE / 4)
#define BITS_PER_BM  (YCFS_BLOCK_SIZE * 8)

/* 64-bit LBA math: a block number can reach 2^32 (16TB) and the sector
 * index of block N is N*8, which overflows 32 bits from 2TB up. */
/* ---- transactions (docs/atomic_metadata.md) ----
 * While a transaction is open (batch_on), write_block() keeps the new contents of a block in this overlay instead of
 * writing it, and read_block() / the bulk read path in ycfs_read_impl() see the overlay first, so the operation behaves
 * as if every write had happened -- but the disk still holds the old state. txn_commit() then writes the whole set to the
 * journal, then one commit record, and only then puts the blocks in their places: after a power cut at any moment,
 * either all of the operation is there or none of it. Used under the storage lock by everything that changes the
 * volume; file contents are not journaled but written to new blocks (copy on write, below). */
#define TX_MAX 64                  /* blocks one transaction holds; the journal needs TX_MAX + 2 */
static int      batch_on = 0, batch_n = 0;
static uint32_t batch_blk[TX_MAX];
static uint8_t  batch_dat[TX_MAX][YCFS_BLOCK_SIZE];
static int batch_find(uint32_t b) {
    for (int i = 0; i < batch_n; i++) if (batch_blk[i] == b) return i;
    return -1;
}
/* The blocks [first, first+count) of a bulk read just came from the disk: put the transaction's newer contents over them. */
static void batch_patch(uint32_t first, uint32_t count, uint8_t* dst) {
    if (!batch_on) return;
    for (int i = 0; i < batch_n; i++) {
        uint32_t b = batch_blk[i];
        if (b < first || b >= first + count) continue;
        uint8_t* d = dst + (uint64_t)(b - first) * YCFS_BLOCK_SIZE;
        for (uint32_t k = 0; k < YCFS_BLOCK_SIZE; k++) d[k] = batch_dat[i][k];
    }
}
static int tx_write_out(void);
static int replay_quiet = 0;            /* the boot self test replays on purpose: nothing to announce */
static int tx_broken = 0;               /* a committed change could not be put in place: no more writes until a reboot */
static void txn_begin(void);
static void txn_abort(void);
static int txn_commit(void);
/* ---- block cache ----
 * Every path lookup reads the same directory, inode and bitmap blocks again. This keeps the last ones read, direct
 * mapped, write-through: the disk is always current, so losing the cache loses nothing. Everything that writes the
 * volume goes through raw_write_block / raw_write_data_blocks, which keep it right. The journal's own blocks are
 * never kept (the DMA self test writes there directly). The memory comes from the caller: a static array this big
 * would push the kernel's variables past 4 MB, where a program's address space hides them. */
#define BC_MAX 512
static uint8_t* bc_mem = 0;
static uint32_t bc_tag[BC_MAX], bc_n = 0;               /* tag: block number + 1; 0 = empty */
static void bc_drop_all(void) { for (uint32_t i = 0; i < BC_MAX; i++) bc_tag[i] = 0; }
void ycfs_cache_enable(void* mem, uint32_t blocks) {
    bc_drop_all();
    bc_mem = (uint8_t*)mem;
    bc_n = mem ? (blocks > BC_MAX ? BC_MAX : blocks) : 0;
}
static int bc_usable(uint32_t b) {
    return bc_n && !(sb.journal_num_blocks && b >= sb.journal_start_block && b < sb.journal_start_block + sb.journal_num_blocks);
}
static void bc_copy(uint8_t* to, const uint8_t* from) { for (uint32_t k = 0; k < YCFS_BLOCK_SIZE; k++) to[k] = from[k]; }
/* A block was written (ok), or a write of it failed and its contents on disk are unknown. */
static void bc_written(uint32_t b, const void* buf, int ok) {
    if (!bc_n || bc_tag[b % bc_n] != b + 1) return;
    if (ok) bc_copy(bc_mem + (uint64_t)(b % bc_n) * YCFS_BLOCK_SIZE, (const uint8_t*)buf);
    else bc_tag[b % bc_n] = 0;
}

static int read_block(uint32_t block_num, void* buf) {
    if (batch_on) {
        int i = batch_find(block_num);
        if (i >= 0) { uint8_t* d = (uint8_t*)buf; for (uint32_t k = 0; k < YCFS_BLOCK_SIZE; k++) d[k] = batch_dat[i][k]; return 0; }
    }
    uint8_t* slot = 0;
    if (bc_usable(block_num)) {
        slot = bc_mem + (uint64_t)(block_num % bc_n) * YCFS_BLOCK_SIZE;
        if (bc_tag[block_num % bc_n] == block_num + 1) { bc_copy((uint8_t*)buf, slot); return 0; }
    }
    uint64_t lba = (uint64_t)YCFS_START_LBA + (uint64_t)block_num * SECTORS_PER_BLOCK;
    if (ata_read_sectors(lba, (uint8_t)SECTORS_PER_BLOCK, buf) != 0) return -1;
    if (slot) { bc_copy(slot, (const uint8_t*)buf); bc_tag[block_num % bc_n] = block_num + 1; }
    return 0;
}

static uint32_t bbm_blocks(void) { return sb.block_bitmap_blocks ? sb.block_bitmap_blocks : 1; }
static uint32_t ibm_blocks(void) { return sb.inode_bitmap_blocks ? sb.inode_bitmap_blocks : 1; }

/* Cache of the two pointer blocks a block lookup walks (slot 0: the
 * indirect block, or the double-indirect root; slot 1: the leaf pointer
 * block under it). Without this every data block of a large file costs
 * up to two extra disk reads. A slot is valid when blk != 0 (block 0 is
 * the superblock, never a pointer block). All writes to pointer blocks go
 * through ps_store()/ps_create(), which keep the cache coherent. */
typedef struct { uint32_t blk; int dirty; uint32_t p[PPB]; } ptrslot_t;
static ptrslot_t ps[2];
/* While ycfs_write() runs it sets defer_ptr: updates to a pointer block are
 * then kept in the cache (dirty) and written once, when the slot is reused
 * or the call ends, instead of after every single new data block. */
static int defer_ptr = 0;
static int ps_store(int slot);
static int ps_flush_all(void) {
    int rc = 0;
    for (int i = 0; i < 2; i++)
        if (ps[i].blk && ps[i].dirty && ps_store(i) != 0) rc = -1;
    return rc;
}
static void ps_invalidate(void) {
    ps_flush_all();
    ps[0].blk = 0; ps[1].blk = 0; ps[0].dirty = 0; ps[1].dirty = 0;
}
static int ps_load(int slot, uint32_t blk) {
    if (ps[slot].blk == blk) return 0;
    if (ps[slot].blk && ps[slot].dirty && ps_store(slot) != 0) return -1;
    ps[slot].blk = 0; ps[slot].dirty = 0;
    if (read_block(blk, ps[slot].p) != 0) return -1;
    ps[slot].blk = blk;
    return 0;
}
/* Logical block `idx` of `inode` -> physical block. alloc=0: a hole
 * yields *out = 0 and success; alloc=1 allocates what is missing. */
static int bmap(ycfs_inode_t* inode, uint32_t idx, int alloc, uint32_t* out);

static int read_inode(uint32_t inode_num, ycfs_inode_t* out) {
    if (inode_num == 0 || inode_num >= sb.total_inodes) return -1;
    uint32_t inodes_per_block = YCFS_BLOCK_SIZE / sizeof(ycfs_inode_t);
    uint32_t block  = sb.inode_table_block + inode_num / inodes_per_block;
    uint32_t idx_in = inode_num % inodes_per_block;

    static uint8_t blockbuf[YCFS_BLOCK_SIZE];
    if (read_block(block, blockbuf) != 0) return -1;
    ycfs_inode_t* table = (ycfs_inode_t*)blockbuf;
    *out = table[idx_in];
    return 0;
}

int ycfs_init(void) {
    static uint8_t blockbuf[YCFS_BLOCK_SIZE];
    uint32_t lba = YCFS_START_LBA;
    if (ata_read_sectors(lba, (uint8_t)SECTORS_PER_BLOCK, blockbuf) != 0) {
        vga_puts_color("  [!!] YCFS: superblock read failed\n", VGA_LIGHT_RED, VGA_BLACK);
        return -1;
    }
    ycfs_superblock_t* s = (ycfs_superblock_t*)blockbuf;
    if (s->magic != YCFS_MAGIC) {
        vga_puts_color("  [!!] YCFS: bad magic (not formatted?)\n", VGA_LIGHT_RED, VGA_BLACK);
        return -1;
    }
    if (s->version != 1 && s->version != 2) {
        vga_puts_color("  [!!] YCFS: unsupported format version\n", VGA_LIGHT_RED, VGA_BLACK);
        return -1;
    }
    if (s->block_size != YCFS_BLOCK_SIZE) {
        vga_puts_color("  [!!] YCFS: unsupported block size\n", VGA_LIGHT_RED, VGA_BLACK);
        return -1;
    }
    sb = *s;
    /* The bitmaps must be long enough to cover every block/inode, or the
     * allocator would index past them. */
    if ((uint64_t)bbm_blocks() * BITS_PER_BM < sb.total_blocks ||
        (uint64_t)ibm_blocks() * BITS_PER_BM < sb.total_inodes) {
        vga_puts_color("  [!!] YCFS: bitmap too short for geometry\n", VGA_LIGHT_RED, VGA_BLACK);
        return -1;
    }
    ps_invalidate();
    bc_drop_all();
    initialized = 1;
    tx_broken = 0;
    ycfs_journal_replay();
    if (ata_read_sectors(lba, (uint8_t)SECTORS_PER_BLOCK, blockbuf) == 0 && s->magic == YCFS_MAGIC) sb = *s;   /* replay may have changed it */
    /* The disk is "in use" from the moment it is mounted until a proper shutdown says otherwise. Finding it in use
     * here means the last session never got to shut down (a crash, a hang, a power cut, a closed window): sweep it
     * back to a consistent state before anything else touches it. */
    rec_info.ran = 0;
    if (sb.state != YCFS_STATE_CLEAN) ycfs_recover();
    sb.state = YCFS_STATE_MOUNTED;
    sb.mount_count++;
    write_superblock();
    ata_flush_now();
    if (rec_info.ran)
        vga_puts_color(rec_repaired()
                       ? "  [OK] YCFS: unclean shutdown detected, disk repaired\n"
                       : "  [OK] YCFS: unclean shutdown detected, disk checked (nothing to repair)\n",
                       VGA_YELLOW, VGA_BLACK);
    if (rec_info.ran) {                                   /* say what was found, right here on the boot screen */
        char rb[320];
        if (ycfs_recovery_summary(rb, (int)sizeof rb)) {
            vga_puts_color("       ", VGA_YELLOW, VGA_BLACK);
            vga_puts_color(rb, VGA_YELLOW, VGA_BLACK);
            vga_puts_color("\n", VGA_YELLOW, VGA_BLACK);
        }
    }
    vga_puts_color("  [OK] YCFS filesystem mounted\n", VGA_LIGHT_GREEN, VGA_BLACK);
    return 0;
}

uint32_t ycfs_root_inode(void) {
    return sb.root_inode;
}

/* Read `size` bytes starting at `offset` from the given inode's data,
 * walking direct, indirect and double-indirect pointers. A hole (zero
 * pointer) ends the read early, same as before. */
static int64_t ycfs_read_impl(uint32_t inode_num, uint64_t offset, uint32_t size, void* buf) {
    if (!initialized) return -1;
    ycfs_inode_t inode;
    if (read_inode(inode_num, &inode) != 0) return -1;

    uint8_t* dst = (uint8_t*)buf;
    uint32_t bytes_read = 0;
    static uint8_t blockbuf[YCFS_BLOCK_SIZE];

    while (bytes_read < size && offset < inode.size) {
        uint32_t block_idx = (uint32_t)(offset / YCFS_BLOCK_SIZE);
        uint32_t block_off = (uint32_t)(offset % YCFS_BLOCK_SIZE);
        uint32_t phys_block;

        if (bmap(&inode, block_idx, 0, &phys_block) != 0) break;
        if (!phys_block) break;

        /* Whole blocks: read a run of physically contiguous blocks (up to 31 = 248 sectors) with ONE
         * disk command, straight into the caller's buffer. */
        if (block_off == 0 && size - bytes_read >= YCFS_BLOCK_SIZE && inode.size - offset >= YCFS_BLOCK_SIZE) {
            uint32_t want_blocks = (size - bytes_read) / YCFS_BLOCK_SIZE;
            uint64_t file_blocks = (inode.size - offset) / YCFS_BLOCK_SIZE;
            if (want_blocks > RDRUN_BLOCKS) want_blocks = RDRUN_BLOCKS;
            if ((uint64_t)want_blocks > file_blocks) want_blocks = (uint32_t)file_blocks;
            uint32_t run = 1;
            while (run < want_blocks) {
                uint32_t nxt;
                if (bmap(&inode, block_idx + run, 0, &nxt) != 0 || nxt != phys_block + run) break;
                run++;
            }
            uint64_t lba = (uint64_t)YCFS_START_LBA + (uint64_t)phys_block * SECTORS_PER_BLOCK;
            if (ata_read_sectors(lba, (uint8_t)(run * SECTORS_PER_BLOCK), dst + bytes_read) != 0) break;
            batch_patch(phys_block, run, dst + bytes_read);             /* a transaction in progress has newer contents than the disk */
            bytes_read += run * YCFS_BLOCK_SIZE;
            offset     += (uint64_t)run * YCFS_BLOCK_SIZE;
            continue;
        }

        if (read_block(phys_block, blockbuf) != 0) break;

        uint32_t chunk = YCFS_BLOCK_SIZE - block_off;
        uint32_t remaining_want = size - bytes_read;
        uint64_t remaining_file = inode.size - offset;
        if (chunk > remaining_want) chunk = remaining_want;
        if ((uint64_t)chunk > remaining_file) chunk = (uint32_t)remaining_file;

        for (uint32_t k = 0; k < chunk; k++) dst[bytes_read + k] = blockbuf[block_off + k];
        bytes_read += chunk;
        offset     += chunk;
    }
    return (int64_t)bytes_read;
}

/* Scan a directory inode's dirent stream for `name`. */
static int ycfs_lookup_impl(uint32_t dir_inode, const char* name,
                uint32_t* out_inode, uint32_t* out_type, uint64_t* out_size) {
    if (!initialized) return -1;
    ycfs_inode_t dir;
    if (read_inode(dir_inode, &dir) != 0) return -1;
    if (dir.mode != YCFS_TYPE_DIR) return -1;

    static uint8_t dirbuf[YCFS_BLOCK_SIZE];
    uint64_t remaining = dir.size;
    uint64_t offset = 0;

    while (remaining > 0) {
        uint32_t chunk = remaining > YCFS_BLOCK_SIZE ? YCFS_BLOCK_SIZE : (uint32_t)remaining;
        int64_t n = ycfs_read(dir_inode, offset, chunk, dirbuf);
        if (n <= 0) break;

        uint32_t entries = (uint32_t)n / sizeof(ycfs_dirent_t);
        ycfs_dirent_t* ents = (ycfs_dirent_t*)dirbuf;
        for (uint32_t i = 0; i < entries; i++) {
            if (ents[i].inode == 0) continue;
            int match = 1;
            for (int k = 0; k < 56; k++) {
                if (ents[i].name[k] != name[k]) { match = 0; break; }
                if (ents[i].name[k] == 0) break;
            }
            if (match) {
                ycfs_inode_t child;
                if (read_inode(ents[i].inode, &child) != 0) return -1;
                *out_inode = ents[i].inode;
                *out_type  = child.mode;
                *out_size  = child.size;
                return 0;
            }
        }
        offset    += n;
        remaining -= (uint64_t)n;
    }
    return -1;
}

/* ==================== Phase 2: writes ==================== */

static int raw_write_block(uint32_t block_num, const void* buf) {
    if (tx_broken) return -1;
    uint64_t lba = (uint64_t)YCFS_START_LBA + (uint64_t)block_num * SECTORS_PER_BLOCK;
    int r = ata_write_sectors(lba, (uint8_t)SECTORS_PER_BLOCK, buf);
    bc_written(block_num, buf, r == 0);
    return r;
}

/* Write `count` consecutive blocks starting at `start`. One ATA command (and
 * one drive-cache flush) per up-to-31 blocks instead of one per block:
 * 31 blocks = 248 sectors, the most a single ATA command can carry (255). */
#define WRUN_BLOCKS 31
/* Plain file data: written without a cache flush after each command. The driver flushes before the
 * next ordinary write, and every ycfs_write ends with the inode write, so the data is on the disk
 * before the metadata that refers to it, and flushed before the call returns. */
static int raw_write_data_blocks(uint32_t start, uint32_t count, const void* buf) {
    if (tx_broken) return -1;
    const uint8_t* p = (const uint8_t*)buf;
    while (count) {
        uint32_t n = count > WRUN_BLOCKS ? WRUN_BLOCKS : count;
        uint64_t lba = (uint64_t)YCFS_START_LBA + (uint64_t)start * SECTORS_PER_BLOCK;
        int r = ata_write_sectors_nf(lba, (uint8_t)(n * SECTORS_PER_BLOCK), p);
        for (uint32_t i = 0; i < n; i++) bc_written(start + i, p + (uint64_t)i * YCFS_BLOCK_SIZE, r == 0);
        if (r != 0) return -1;
        start += n; count -= n; p += (uint64_t)n * YCFS_BLOCK_SIZE;
    }
    return 0;
}


/* ---- the journal ----
 * Block 0 of the journal region: a descriptor (which blocks, a checksum); blocks 1..n: their new contents; block n+1:
 * the commit record. Only a commit record that matches the descriptor, with a matching checksum over what is really in
 * the journal, makes the transaction count. Block 0 is zeroed once every block is in its place. */
#define TX_DESC_MAGIC   0x32524A59u   /* "YJR2" */
#define TX_COMMIT_MAGIC 0x32434A59u   /* "YJC2" */
typedef struct { uint32_t magic, count; uint64_t seq, sum; } tx_rec_t;
static uint32_t tx_counter = 0;
static uint32_t tx_split = 0;         /* transactions that did not fit and were written in two parts (not atomic) */
static union { uint8_t b[YCFS_BLOCK_SIZE]; tx_rec_t h; } tx_blk;        /* a journal record being written or read */

static uint64_t tx_sum(uint32_t n) {                        /* FNV-1a over the targets and contents in the overlay */
    uint64_t h = 1469598103934665603ull;
    for (uint32_t i = 0; i < n; i++) {
        h = (h ^ batch_blk[i]) * 1099511628211ull;
        for (uint32_t k = 0; k < YCFS_BLOCK_SIZE; k++) h = (h ^ batch_dat[i][k]) * 1099511628211ull;
    }
    return h;
}
static void tx_record(uint32_t magic, uint32_t n, uint64_t seq, uint64_t sum) {
    for (uint32_t i = 0; i < YCFS_BLOCK_SIZE; i++) tx_blk.b[i] = 0;
    tx_blk.h.magic = magic; tx_blk.h.count = n; tx_blk.h.seq = seq; tx_blk.h.sum = sum;
}
/* The descriptor and the n blocks of the overlay, flushed. The transaction does not count yet. */
static int tx_journal(uint32_t n, uint64_t seq, uint64_t sum) {
    tx_record(TX_DESC_MAGIC, n, seq, sum);
    uint32_t* targets = (uint32_t*)(tx_blk.b + sizeof(tx_rec_t));
    for (uint32_t i = 0; i < n; i++) targets[i] = batch_blk[i];
    if (raw_write_data_blocks(sb.journal_start_block, 1, tx_blk.b) != 0) return -1;
    if (raw_write_data_blocks(sb.journal_start_block + 1, n, batch_dat) != 0) return -1;
    return ata_flush_now();
}
static int tx_commit_record(uint32_t n, uint64_t seq, uint64_t sum) {       /* one flushed write: the moment it happens */
    tx_record(TX_COMMIT_MAGIC, n, seq, sum);
    return raw_write_block(sb.journal_start_block + 1 + n, tx_blk.b);
}
/* Not flushed: the next flush takes it along. A clear that is lost to a power cut leaves the LAST committed change
 * in the journal, whose blocks are all in place already, so applying it again changes nothing. (Any later change to
 * those blocks is another transaction, which replaces the journal and flushes first.) */
static int tx_clear_journal(void) {
    for (uint32_t i = 0; i < YCFS_BLOCK_SIZE; i++) tx_blk.b[i] = 0;
    return raw_write_data_blocks(sb.journal_start_block, 1, tx_blk.b);
}
static int tx_write_home(uint32_t n) {
    int r = 0;
    for (uint32_t i = 0; i < n; i++) if (raw_write_data_blocks(batch_blk[i], 1, batch_dat[i]) != 0) r = -1;
    if (ata_flush_now() != 0) r = -1;
    return r;
}
/* The journal holds a committed change that is not in place. Writing anything else would overwrite the journal or build
 * on the old blocks, so the file system takes no more writes; the next mount applies the journal. */
static void tx_stop(void) {
    tx_broken = 1;
    vga_puts_color("  [!!] YCFS: disk write failed; the file system is read-only until a restart\n", VGA_LIGHT_RED, VGA_BLACK);
}
/* Make the overlay durable. -1: nothing happened (the disk holds the old state). */
static int tx_write_out(void) {
    uint32_t n = (uint32_t)batch_n;
    if (n == 0) return 0;
    if (sb.journal_num_blocks < n + 2) return tx_write_home(n);        /* a disk formatted without a journal */
    uint64_t seq = ((uint64_t)sb.mount_count << 32) | ++tx_counter, sum = tx_sum(n);
    if (tx_journal(n, seq, sum) != 0 || tx_commit_record(n, seq, sum) != 0) {
        tx_clear_journal();                                            /* make sure a half-written commit cannot count */
        return -1;
    }
    /* committed: from here on the operation has happened. */
    for (int attempt = 0; attempt < 3; attempt++) if (tx_write_home(n) == 0) { tx_clear_journal(); return 0; }
    tx_stop();
    return 0;
}

static int write_block(uint32_t block_num, const void* buf) {
    if (!batch_on) return raw_write_block(block_num, buf);
    int i = batch_find(block_num);
    if (i < 0) {
        int cap = TX_MAX;
        if (sb.journal_num_blocks >= 3 && sb.journal_num_blocks - 2 < TX_MAX) cap = (int)sb.journal_num_blocks - 2;
        if (batch_n >= cap) { tx_write_out(); batch_n = 0; tx_split++; }   /* only a huge delete on a huge volume */
        i = batch_n++; batch_blk[i] = block_num;
    }
    const uint8_t* s = (const uint8_t*)buf;
    for (uint32_t k = 0; k < YCFS_BLOCK_SIZE; k++) batch_dat[i][k] = s[k];
    return 0;
}

/* At mount: apply a transaction that committed but may not be in place; drop anything else. (A leftover of the old
 * journal format is only dropped: that format wrote every block in place before committing.) */
static void ycfs_journal_replay(void) {
    if (sb.journal_num_blocks < 3) return;
    if (read_block(sb.journal_start_block, tx_blk.b) != 0 || tx_blk.h.magic == 0) return;
    tx_rec_t d = tx_blk.h;
    int apply = d.magic == TX_DESC_MAGIC && d.count > 0 && d.count <= TX_MAX && d.count + 2 <= sb.journal_num_blocks;
    if (apply) {
        const uint32_t* targets = (const uint32_t*)(tx_blk.b + sizeof(tx_rec_t));
        for (uint32_t i = 0; i < d.count; i++) {
            batch_blk[i] = targets[i];
            if (targets[i] >= sb.total_blocks ||
                (targets[i] >= sb.journal_start_block && targets[i] < sb.journal_start_block + sb.journal_num_blocks)) apply = 0;
        }
    }
    if (apply)
        apply = read_block(sb.journal_start_block + 1 + d.count, tx_blk.b) == 0 && tx_blk.h.magic == TX_COMMIT_MAGIC &&
                tx_blk.h.count == d.count && tx_blk.h.seq == d.seq && tx_blk.h.sum == d.sum;
    for (uint32_t i = 0; apply && i < d.count; i++) if (read_block(sb.journal_start_block + 1 + i, batch_dat[i]) != 0) apply = 0;
    if (apply && tx_sum(d.count) == d.sum) {
        if (tx_write_home(d.count) != 0) { tx_stop(); return; }        /* keep the journal for the next mount */
        if (!replay_quiet) vga_puts_color("  [OK] YCFS journal: completed an interrupted operation\n", VGA_LIGHT_GREEN, VGA_BLACK);
    }
    tx_clear_journal();
}

/* Proves at boot that replay makes the right call: a journaled but uncommitted change is dropped, a committed one that
 * never reached its place is applied. Uses the volume's last block and puts back what was in it. */
static int ycfs_journal_self_test_impl(void) {
    if (sb.journal_num_blocks < 6) return -1;
    uint32_t scratch = sb.total_blocks - 1;
    static uint8_t orig[YCFS_BLOCK_SIZE], check[YCFS_BLOCK_SIZE];
    if (read_block(scratch, orig) != 0) return -1;
    int ok = 1;
    for (int commit = 0; commit < 2; commit++) {
        for (int i = 0; i < YCFS_BLOCK_SIZE; i++) check[i] = 0;
        raw_write_block(scratch, check);
        batch_blk[0] = scratch;
        for (int i = 0; i < YCFS_BLOCK_SIZE; i++) batch_dat[0][i] = 0xBB;
        uint64_t seq = ((uint64_t)sb.mount_count << 32) | ++tx_counter, sum = tx_sum(1);
        if (tx_journal(1, seq, sum) != 0) ok = 0;
        if (commit && tx_commit_record(1, seq, sum) != 0) ok = 0;
        replay_quiet = 1;
        ycfs_journal_replay();
        replay_quiet = 0;
        read_block(scratch, check);
        for (int i = 0; i < YCFS_BLOCK_SIZE; i++) if (check[i] != (commit ? 0xBB : 0)) ok = 0;
    }
    raw_write_block(scratch, orig);
    return ok ? 0 : -1;
}

static int write_superblock(void) {
    static uint8_t blockbuf[YCFS_BLOCK_SIZE];
    for (int i = 0; i < YCFS_BLOCK_SIZE; i++) blockbuf[i] = 0;
    ycfs_superblock_t* s = (ycfs_superblock_t*)blockbuf;
    *s = sb;
    return write_block(0, blockbuf);
}

/* Change counter: write_inode is the one place every create / write / delete / rename / truncate goes
 * through, so counting there cannot miss a change. Starts at 1 so "0" can mean "never looked". */
static uint64_t fs_change_seq = 1;
uint64_t ycfs_change_seq(void) { return fs_change_seq; }

/* Current time for time stamps (seconds since 1970, see fstime.h); 0 when the clock cannot be read. */
static uint64_t fs_now(void) {
    rtc_time_t t;
    if (rtc_read(&t) != 0) return 0;
    return fst_from_civil((int)t.year, (int)t.month, (int)t.day, (int)t.hour, (int)t.minute, (int)t.second);
}

static int write_inode(uint32_t inode_num, const ycfs_inode_t* in) {
    fs_change_seq++;
    uint32_t inodes_per_block = YCFS_BLOCK_SIZE / sizeof(ycfs_inode_t);
    uint32_t block  = sb.inode_table_block + inode_num / inodes_per_block;
    uint32_t idx_in = inode_num % inodes_per_block;
    static uint8_t blockbuf[YCFS_BLOCK_SIZE];
    if (read_block(block, blockbuf) != 0) return -1;
    ycfs_inode_t* table = (ycfs_inode_t*)blockbuf;
    table[idx_in] = *in;
    return write_block(block, blockbuf);
}

/* ---- bitmap allocator ----
 * Bitmaps can span many blocks (a 1TB disk has 32MB of block bitmap), so
 * one block at a time is cached. Allocation writes through immediately
 * (a crash must never leave a used block marked free); freeing is
 * deferred -- the caller batches many frees and calls free_flush() --
 * since a crash mid-free only leaks blocks, which is harmless. */
static uint8_t  bm_buf[YCFS_BLOCK_SIZE];
static uint32_t bm_blk   = 0xFFFFFFFFu;   /* which block bm_buf holds */
static int      bm_dirty = 0;
static int      sb_dirty = 0;             /* superblock counters need writing */

static int bm_flush(void) {
    if (bm_blk != 0xFFFFFFFFu && bm_dirty) {
        bm_dirty = 0;
        return write_block(bm_blk, bm_buf);
    }
    return 0;
}
static int bm_load(uint32_t blk) {
    if (bm_blk == blk) return 0;
    if (bm_flush() != 0) return -1;
    bm_blk = 0xFFFFFFFFu;
    if (read_block(blk, bm_buf) != 0) return -1;
    bm_blk = blk;
    return 0;
}

/* Find and claim a free bit, searching forward from `hint` and wrapping
 * once. Caller updates the relevant sb.free_* counter and persists the
 * superblock. Skips fully-used 64-bit words, so a mostly-full bitmap is
 * scanned quickly. */
static int alloc_bit(uint32_t bitmap_start, uint32_t nbm, uint32_t total_bits,
                     uint32_t hint, uint32_t* out_idx, int flush) {
    uint32_t nblocks = (uint32_t)(((uint64_t)total_bits + BITS_PER_BM - 1) / BITS_PER_BM);
    if (nblocks > nbm) nblocks = nbm;
    if (hint >= total_bits) hint = 0;
    uint32_t start_blk = hint / BITS_PER_BM;

    for (uint32_t k = 0; k <= nblocks; k++) {
        uint32_t bi = (start_blk + k) % nblocks;
        if (bm_load(bitmap_start + bi) != 0) return -1;
        uint32_t from  = (k == 0) ? (hint % BITS_PER_BM) : 0;
        uint64_t base  = (uint64_t)bi * BITS_PER_BM;
        uint32_t limit = BITS_PER_BM;
        if (base + limit > total_bits) limit = (uint32_t)(total_bits - base);
        uint32_t i = from;
        while (i < limit) {
            if ((i & 63) == 0 && i + 64 <= limit &&
                *(uint64_t*)(bm_buf + (i >> 3)) == ~0ull) { i += 64; continue; }
            if (!(bm_buf[i >> 3] & (1u << (i & 7)))) {
                bm_buf[i >> 3] |= (uint8_t)(1u << (i & 7));
                bm_dirty = 1;
                if (flush && bm_flush() != 0) return -1;
                *out_idx = (uint32_t)(base + i);
                return 0;
            }
            i++;
        }
    }
    return -1; /* full */
}

static int free_bit(uint32_t bitmap_start, uint32_t idx) {
    if (bm_load(bitmap_start + idx / BITS_PER_BM) != 0) return -1;
    bm_buf[(idx % BITS_PER_BM) >> 3] &= (uint8_t)~(1u << (idx & 7));
    bm_dirty = 1;
    return 0;
}

/* ---- batch block reservation ----
 * Allocating blocks one at a time costs a bitmap write and a superblock
 * write EACH (and every disk write also costs a drive-cache flush). A write
 * of many blocks instead claims them up front: bits are set in the cached
 * bitmap block (written once per bitmap block touched) and the superblock
 * counters are written once. alloc_block_num() then hands the claimed
 * blocks out one by one; pool_release() gives back any that were not
 * needed. A crash in between can only leak blocks, never double-use them. */
#define POOL_MAX 256   /* one 1MB write can claim all its blocks in a single bitmap write */
static uint32_t pool[POOL_MAX];
static uint32_t pool_n = 0, pool_i = 0;
static uint32_t pool_acct = 0;          /* how many of the pooled blocks are already subtracted from sb.free_blocks (ycfs_get_stats) */
static uint32_t pool_want = 0;          /* blocks the running write still expects to need */
static int pool_fill(uint32_t n);       /* defined after the free helpers */
static void pool_release(void);

static int alloc_block_num(uint32_t* out_block) {
    if (pool_i < pool_n) { *out_block = pool[pool_i++]; return 0; }
    if (pool_want > 0) {
        if (pool_fill(pool_want) == 0) {
            pool_want -= (pool_n < pool_want) ? pool_n : pool_want;
            *out_block = pool[pool_i++];
            return 0;
        }
    }
    if (sb.free_blocks == 0) return -1;
    if (alloc_bit(sb.block_bitmap_block, bbm_blocks(), sb.total_blocks,
                  sb.block_hint, out_block, 1) != 0) return -1;
    sb.block_hint = *out_block + 1;
    sb.free_blocks--;
    write_superblock();
    return 0;
}

static int alloc_inode_num(uint32_t* out_inode) {
    if (sb.free_inodes == 0) return -1;
    if (alloc_bit(sb.inode_bitmap_block, ibm_blocks(), sb.total_inodes,
                  sb.inode_hint, out_inode, 1) != 0) return -1;
    sb.inode_hint = *out_inode + 1;
    sb.free_inodes--;
    write_superblock();
    return 0;
}

/* Allocate a fresh, zeroed pointer block into cache slot `slot`. */
static int ps_create(int slot, uint32_t* out_blk, ycfs_inode_t* inode) {
    uint32_t nb;
    if (alloc_block_num(&nb) != 0) return -1;
    if (ps[slot].blk && ps[slot].dirty) ps_store(slot);
    ps[slot].blk = 0; ps[slot].dirty = 0;
    for (uint32_t i = 0; i < PPB; i++) ps[slot].p[i] = 0;
    if (write_block(nb, ps[slot].p) != 0) return -1;
    ps[slot].blk = nb;
    inode->blocks_used++;
    *out_blk = nb;
    return 0;
}
static int ps_store(int slot) {
    int rc = write_block(ps[slot].blk, ps[slot].p);
    ps[slot].dirty = 0;
    return rc;
}
/* Persist a change to a cached pointer block now, or note it for later. */
static int ps_commit(int slot) {
    if (defer_ptr) { ps[slot].dirty = 1; return 0; }
    return ps_store(slot);
}

/* Return the physical block backing logical block `idx` of `inode`,
 * walking 12 direct pointers, then the single-indirect block (1024
 * entries), then the double-indirect block (1024 x 1024 entries) --
 * ~4GB per file. With alloc=1, missing data and pointer blocks are
 * allocated and inode->direct/indirect/dindirect/blocks_used updated
 * (the caller persists the inode). With alloc=0 a hole is reported as
 * *out = 0 with a success return. */
static int bmap(ycfs_inode_t* inode, uint32_t idx, int alloc, uint32_t* out) {
    uint32_t nb;
    if (idx < YCFS_DIRECT_BLOCKS) {
        if (inode->direct[idx] == 0) {
            if (!alloc) { *out = 0; return 0; }
            if (alloc_block_num(&nb) != 0) return -1;
            inode->direct[idx] = nb;
            inode->blocks_used++;
        }
        *out = inode->direct[idx];
        return 0;
    }
    idx -= YCFS_DIRECT_BLOCKS;

    if (idx < PPB) {                                   /* single indirect */
        if (inode->indirect == 0) {
            if (!alloc) { *out = 0; return 0; }
            if (ps_create(0, &nb, inode) != 0) return -1;
            inode->indirect = nb;
        } else if (ps_load(0, inode->indirect) != 0) return -1;
        uint32_t v = ps[0].p[idx];
        if (v == 0) {
            if (!alloc) { *out = 0; return 0; }
            if (alloc_block_num(&nb) != 0) return -1;
            ps[0].p[idx] = nb;
            inode->blocks_used++;
            if (ps_commit(0) != 0) return -1;
            v = nb;
        }
        *out = v;
        return 0;
    }
    idx -= PPB;

    if (idx >= (uint64_t)PPB * PPB) return -1;         /* beyond ~4GB */
    uint32_t l1 = idx / PPB, l2 = idx % PPB;
    if (inode->dindirect == 0) {                       /* double indirect */
        if (!alloc) { *out = 0; return 0; }
        if (ps_create(0, &nb, inode) != 0) return -1;
        inode->dindirect = nb;
    } else if (ps_load(0, inode->dindirect) != 0) return -1;
    uint32_t leaf = ps[0].p[l1];
    if (leaf == 0) {
        if (!alloc) { *out = 0; return 0; }
        if (ps_create(1, &leaf, inode) != 0) return -1;
        ps[0].p[l1] = leaf;
        if (ps_commit(0) != 0) return -1;
    } else if (ps_load(1, leaf) != 0) return -1;
    uint32_t v = ps[1].p[l2];
    if (v == 0) {
        if (!alloc) { *out = 0; return 0; }
        if (alloc_block_num(&nb) != 0) return -1;
        ps[1].p[l2] = nb;
        inode->blocks_used++;
        if (ps_commit(1) != 0) return -1;
        v = nb;
    }
    *out = v;
    return 0;
}

/* Write `size` bytes at `offset` into inode_num's data, allocating new
 * blocks as needed and growing inode.size if the write extends past the
 * current end of file. Used for regular file writes AND for appending
 * dirents to a directory's own byte stream (a directory is just a file). */
/* How many NEW pointer blocks (single-indirect, double-indirect root, and
 * double-indirect leaves) writing logical blocks [first, last] will need.
 * Counting them exactly lets ycfs_write() reserve precisely what it will
 * use, so nothing has to be handed back (handing back costs two more
 * disk writes per call). */
static uint32_t ptr_blocks_needed(ycfs_inode_t* inode, uint32_t first, uint32_t last) {
    uint32_t n = 0;
    uint32_t i0 = YCFS_DIRECT_BLOCKS, i1 = YCFS_DIRECT_BLOCKS + PPB;
    if (last >= i0 && first < i1 && inode->indirect == 0) n++;
    if (last >= i1) {
        if (inode->dindirect == 0) n++;
        uint32_t a = (first > i1 ? first : i1) - i1;
        uint32_t b = last - i1;
        uint32_t l1a = a / PPB, l1b = b / PPB;
        if (l1b >= PPB) l1b = PPB - 1;
        for (uint32_t l1 = l1a; l1 <= l1b; l1++) {
            if (inode->dindirect == 0) { n++; continue; }
            if (ps_load(0, inode->dindirect) != 0) return n;
            if (ps[0].p[l1] == 0) n++;
        }
    }
    return n;
}

/* ---- copy on write ----
 * Inside a transaction, a file's data never replaces data the disk's current state refers to: a block that is being
 * overwritten gets a NEW block, the data goes straight there (it is free on disk until the commit), the pointer change
 * is journaled, and the old block is freed by the same commit. Directory blocks go through the journal themselves. */
#define COW_MAX        16384u                 /* overwritten blocks one transaction can replace (64 MiB) */
#define WRITE_TX_BYTES (16u << 20)            /* a longer ycfs_write() commits in pieces of this size */
static uint32_t cow_old[COW_MAX], cow_n = 0;
static void free_block_num(uint32_t block_num);

/* Point logical block `idx`, which is mapped already, at block `nb`. */
static int set_block_ptr(ycfs_inode_t* inode, uint32_t idx, uint32_t nb) {
    if (idx < YCFS_DIRECT_BLOCKS) { inode->direct[idx] = nb; return 0; }
    idx -= YCFS_DIRECT_BLOCKS;
    if (idx < PPB) {
        if (ps_load(0, inode->indirect) != 0) return -1;
        ps[0].p[idx] = nb;
        return ps_commit(0);
    }
    idx -= PPB;
    if (ps_load(0, inode->dindirect) != 0) return -1;
    uint32_t leaf = ps[0].p[idx / PPB];
    if (ps_load(1, leaf) != 0) return -1;
    ps[1].p[idx % PPB] = nb;
    return ps_commit(1);
}

/* Where to write logical block `idx`. *old: where its current contents are (0: it has none yet). */
static int write_target(ycfs_inode_t* inode, uint32_t idx, int cow, uint32_t* old, uint32_t* phys) {
    if (bmap(inode, idx, 0, old) != 0) return -1;
    if (!*old) return bmap(inode, idx, 1, phys);
    if (!cow) { *phys = *old; return 0; }
    if (cow_n >= COW_MAX || alloc_block_num(phys) != 0 || set_block_ptr(inode, idx, *phys) != 0) return -1;
    cow_old[cow_n++] = *old;
    return 0;
}

static int64_t ycfs_write_impl(uint32_t inode_num, uint64_t offset, uint32_t size, const void* buf) {
    if (!initialized) return -1;
    ycfs_inode_t inode;
    if (read_inode(inode_num, &inode) != 0) return -1;

    const uint8_t* src = (const uint8_t*)buf;
    uint32_t bytes_written = 0;
    static uint8_t wbuf[WRUN_BLOCKS * YCFS_BLOCK_SIZE];

    /* Reserve every block this write will need -- data and pointer blocks,
     * counted exactly -- with one bitmap write instead of a bitmap and a
     * superblock write per block. */
    int is_file = inode.mode == YCFS_TYPE_FILE;
    int cow = 0;
    cow_n = 0;
    if (size > 0) {
        uint32_t first = (uint32_t)(offset / YCFS_BLOCK_SIZE);
        uint32_t last  = (uint32_t)((offset + size - 1) / YCFS_BLOCK_SIZE);
        uint32_t need = 0, mapped = 0;
        for (uint32_t idx = first; idx <= last; idx++) {
            uint32_t p;
            if (bmap(&inode, idx, 0, &p) != 0) continue;
            if (p == 0) need++; else mapped++;
        }
        uint32_t extra = need ? ptr_blocks_needed(&inode, first, last) : 0;
        /* Without room for the new copies (a full disk) an overwrite happens in place, as it did before: not
         * atomic, but saving on a full disk keeps working. */
        cow = is_file && batch_on && mapped <= COW_MAX && (uint64_t)need + extra + mapped + 8 <= sb.free_blocks;
        uint32_t fresh = need + (cow ? mapped : 0);
        pool_want = fresh ? fresh + extra : 0;
    }
    /* An overwrite in place (full disk) must not reach the platter before an earlier journal clear does. */
    if (size > 0 && !cow && batch_on && is_file) ata_flush_now();
    defer_ptr = 1;   /* pointer-block updates are written once, below */

    int failed = 0;
    uint32_t last_idx = 0xFFFFFFFFu, last_old = 0, last_phys = 0;   /* the block that ended a run is staged next */
    while (bytes_written < size && !failed) {
        /* Stage a run of physically contiguous blocks, then write the whole
         * run with one command. */
        uint32_t run = 0, run_start = 0, staged = 0;
        while (bytes_written + staged < size && run < WRUN_BLOCKS) {
            uint64_t pos       = offset + bytes_written + staged;
            uint32_t block_idx = (uint32_t)(pos / YCFS_BLOCK_SIZE);
            uint32_t block_off = (uint32_t)(pos % YCFS_BLOCK_SIZE);
            if (block_idx != last_idx) {
                if (write_target(&inode, block_idx, cow, &last_old, &last_phys) != 0) { failed = 1; break; }
                last_idx = block_idx;
            }
            uint32_t phys = last_phys;
            if (run && phys != run_start + run) break;        /* run ends here; this block starts the next one */
            if (!run) run_start = phys;

            uint32_t chunk = YCFS_BLOCK_SIZE - block_off;
            uint32_t remaining = size - bytes_written - staged;
            if (chunk > remaining) chunk = remaining;

            uint8_t* blk = wbuf + (uint64_t)run * YCFS_BLOCK_SIZE;
            if (block_off != 0 || chunk != YCFS_BLOCK_SIZE) {
                /* the rest of the block: what the file had there, zeros if nothing */
                if (!last_old) for (uint32_t k = 0; k < YCFS_BLOCK_SIZE; k++) blk[k] = 0;
                else if (read_block(last_old, blk) != 0) { failed = 1; break; }
            }
            for (uint32_t k = 0; k < chunk; k++) blk[block_off + k] = src[bytes_written + staged + k];
            run++;
            staged += chunk;
        }
        if (run == 0) break;

        int werr = 0;
        if (batch_on && !is_file) {                      /* a directory's blocks are metadata: journaled */
            for (uint32_t i = 0; i < run && !werr; i++)
                if (write_block(run_start + i, wbuf + (uint64_t)i * YCFS_BLOCK_SIZE) != 0) werr = 1;
        } else {
            if (raw_write_data_blocks(run_start, run, wbuf) != 0) werr = 1;
        }
        if (werr) { failed = 1; break; }
        bytes_written += staged;
    }

    if (ps_flush_all() != 0) failed = 1;
    defer_ptr = 0;
    pool_release();                                     /* return blocks reserved but not used */
    for (uint32_t i = 0; i < cow_n; i++) free_block_num(cow_old[i]);   /* freed by the commit, not before */
    cow_n = 0;

    uint64_t new_end = offset + bytes_written;
    if (new_end > inode.size) inode.size = new_end;
    { uint64_t now = fs_now(); if (now) inode.mtime = now; }
    write_inode(inode_num, &inode);
    return (int64_t)bytes_written;
}

static int append_dirent(uint32_t dir_inode, uint32_t child_inode, const char* name, uint32_t type) {
    ycfs_inode_t dir;
    if (read_inode(dir_inode, &dir) != 0) return -1;

    ycfs_dirent_t d;
    d.inode = child_inode;
    d.rec_len = sizeof(ycfs_dirent_t);
    int nlen = 0; while (name[nlen] && nlen < 55) nlen++;
    d.name_len = (uint8_t)nlen;
    d.file_type = (uint8_t)type;
    for (int i = 0; i < 56; i++) d.name[i] = (i < nlen) ? name[i] : 0;

    int64_t n = ycfs_write(dir_inode, dir.size, sizeof(d), &d);
    return (n == (int64_t)sizeof(d)) ? 0 : -1;
}

/* Create a new file or directory named `name` inside dir_inode.
 * Fails if the name already exists. */
static int ycfs_create_impl(uint32_t dir_inode, const char* name, uint32_t type, uint32_t* out_inode) {
    if (!initialized) return -1;

    uint32_t existing_inode, existing_type; uint64_t existing_size;
    if (ycfs_lookup(dir_inode, name, &existing_inode, &existing_type, &existing_size) == 0)
        return -1; /* already exists */

    txn_begin();

    uint32_t new_inode_num;
    if (alloc_inode_num(&new_inode_num) != 0) { txn_abort(); return -1; }

    ycfs_inode_t ni;
    uint8_t* p = (uint8_t*)&ni;
    for (uint32_t i = 0; i < sizeof(ni); i++) p[i] = 0;
    ni.mode        = type;
    ni.size        = 0;
    ni.links_count = 1;
    ni.blocks_used = 0;
    ni.ctime = fs_now();
    ni.mtime = ni.ctime;
    /* Owner/permission defaults — mirrors mkycfs.py's pack_inode defaults
     * (0755 dirs / 0644 files) and assigns ownership to whoever is
     * creating the file. Unknown session (pre-login bootstrap, e.g.
     * first-time auth.dat creation) defaults to root ownership, matching
     * how the seeded filesystem itself is entirely root-owned. */
    uint32_t creator_uid = YCFS_ROOT_UID, creator_gid = YCFS_ROOT_GID;
    session_lookup(&creator_uid, &creator_gid); /* leaves root defaults on failure */
    ni.uid  = creator_uid;
    ni.gid  = creator_gid;
    ni.perm = (type == YCFS_TYPE_DIR) ? 0755 : 0644;
    if (write_inode(new_inode_num, &ni) != 0) { txn_abort(); return -1; }

    if (append_dirent(dir_inode, new_inode_num, name, type) != 0) { txn_abort(); return -1; }

    if (txn_commit() != 0) return -1;
    if (out_inode) *out_inode = new_inode_num;
    return 0;
}

/* ==================== Phase 2: unlink / mkdir / rename / list ==================== */

/* Deferred frees: mark in the cached bitmap and bump the in-memory
 * counters; free_flush() persists the bitmap block and superblock. */
static void free_block_num(uint32_t block_num) {
    if (block_num < sb.data_start_block || block_num >= sb.total_blocks) return; /* corrupt pointer */
    if (free_bit(sb.block_bitmap_block, block_num) == 0) {
        sb.free_blocks++;
        if (block_num < sb.block_hint) sb.block_hint = block_num;
        sb_dirty = 1;
    }
}

void (*ycfs_inode_gone)(uint32_t inode_num);      /* fsapi.c: open descriptors of a deleted file must not reach its successor */
static void free_inode_num(uint32_t inode_num) {
    if (inode_num == 0 || inode_num >= sb.total_inodes) return;
    if (free_bit(sb.inode_bitmap_block, inode_num) == 0) {
        sb.free_inodes++;
        if (inode_num < sb.inode_hint) sb.inode_hint = inode_num;
        sb_dirty = 1;
        if (ycfs_inode_gone) ycfs_inode_gone(inode_num);
    }
}

static void free_flush(void) {
    bm_flush();
    if (sb_dirty) { write_superblock(); sb_dirty = 0; }
}

static ycfs_superblock_t tx_sb;          /* the in-memory superblock as it was, for an abort */
static int tx_sb_dirty;
static int tx_depth = 0, tx_failed = 0;  /* transactions nest: a save is one, its create and writes are inside it */
static void txn_begin(void) {
    if (tx_depth++) return;
    tx_failed = 0; tx_sb = sb; tx_sb_dirty = sb_dirty; batch_n = 0; batch_on = 1;
}
/* Forget the transaction: the disk was not touched, so only what is remembered in memory has to go back. */
static void txn_abort(void) {
    tx_failed = 1;                                   /* an inner abort dooms the whole transaction */
    if (--tx_depth) return;
    batch_on = 0; batch_n = 0;
    sb = tx_sb; sb_dirty = tx_sb_dirty;
    bm_blk = 0xFFFFFFFFu; bm_dirty = 0;
    pool_n = pool_i = pool_acct = 0; pool_want = 0;
    ps[0].blk = ps[1].blk = 0; ps[0].dirty = ps[1].dirty = 0; defer_ptr = 0;
}
static int txn_commit(void) {
    if (tx_depth > 1) { tx_depth--; return 0; }      /* the outermost commit is the moment */
    if (tx_failed) { txn_abort(); return -1; }
    free_flush();
    if (ps_flush_all() != 0 || tx_write_out() != 0) { txn_abort(); return -1; }
    batch_on = 0; batch_n = 0; tx_depth = 0;
    return 0;
}

/* ======================================================================================================
 * Boot-time recovery: the "fsck" that runs by itself after an unclean shutdown.
 *
 * Why it is still needed. Operations are atomic (the journal above and copy on write), but:
 *   - a write on a full disk overwrites in place, and a very long one commits in pieces.
 *   - disks written by v57 or older can still hold orphans and leaks from a cut back then.
 *   - counters (free blocks, a file's block count) can lag behind what really happened.
 *
 * What it does, in this order (the same order tools/ycfs.py fsck --repair uses):
 *   1. REACHABILITY   walk every directory from the root and note which inodes a name leads to.
 *   2. INODE BITS     reachable but marked free -> marked used again (otherwise the inode could be handed out and
 *                     overwritten); marked used but unreachable and not a real inode -> freed.
 *   3. BLOCKS         rebuild from every in-use inode's pointers (direct, indirect, double indirect, and the pointer
 *                     blocks themselves) which blocks are really owned, one window of REC_WIN blocks at a time (so the
 *                     memory is fixed, whatever the disk size), and compare with the bitmap:
 *                        marked used, owned by nobody  -> freed       (the leaks)
 *                        owned by a file, marked free  -> marked used (cannot happen by design; repaired if it does)
 *                     Also corrects each file's own block count. Free-block counter recomputed.
 *   4. ORPHANS        a real inode nobody names -> linked into /lost+found as "#<inode number>" (created if missing),
 *                     exactly what fsck does: nothing is thrown away, the user can look at it and delete it.
 *   5. COUNTERS       free-inode counter recomputed.
 * It NEVER frees a block that any file owns, and never changes a block two files both claim (only reported).
 * It runs only when the superblock says the previous session did not end with a proper shutdown. */
#ifndef REC_WIN                                    /* (the host tests shrink it to exercise the many-windows path) */
#define REC_WIN        (1u << 20)                  /* blocks examined per pass (4 GiB); the map is 128 KiB */
#endif
#define REC_MAX_INODES (1u << 20)                  /* reachability needs a bit per inode; bigger tables skip steps 1, 2 and 4 */
#define REC_STACK      4096
static uint8_t  rec_map[REC_WIN / 8];
static uint8_t  rec_reach[REC_MAX_INODES / 8];
static uint8_t  rec_child[REC_MAX_INODES / 8];
static uint32_t rec_stack[REC_STACK];
static uint32_t rec_l1[PPB], rec_l2[PPB];
static uint8_t  rec_ibuf[YCFS_BLOCK_SIZE];
static uint8_t  rec_dbuf[YCFS_BLOCK_SIZE];
static uint32_t rec_lo, rec_hi, rec_own;           /* the window being built; blocks one inode owns */
static int      rec_first_pass;
#define RB(map, i)     (((map)[(i) >> 3] >> ((i) & 7)) & 1u)
#define RSET(map, i)   ((map)[(i) >> 3] |= (uint8_t)(1u << ((i) & 7)))

static void rec_mark(uint32_t b) {
    if (b == 0) return;
    if (b < sb.data_start_block || b >= sb.total_blocks) { if (rec_first_pass) rec_info.bad_pointers++; return; }
    rec_own++;                                   /* every owned block, in every pass: only the first pass uses the total */
    if (b < rec_lo || b >= rec_hi) return;
    uint32_t i = b - rec_lo;
    if (RB(rec_map, i)) { if (rec_first_pass) rec_info.double_claimed++; }
    RSET(rec_map, i);
}
static int rec_ptr_ok(uint32_t b) { return b >= sb.data_start_block && b < sb.total_blocks; }

/* Marks every block one inode owns: its data blocks and the pointer blocks that lead to them. */
static void rec_walk_inode(const ycfs_inode_t* in) {
    for (int i = 0; i < YCFS_DIRECT_BLOCKS; i++) rec_mark(in->direct[i]);
    if (in->indirect) {
        rec_mark(in->indirect);
        if (rec_ptr_ok(in->indirect) && read_block(in->indirect, rec_l1) == 0)
            for (uint32_t i = 0; i < PPB; i++) rec_mark(rec_l1[i]);
    }
    if (in->dindirect) {
        rec_mark(in->dindirect);
        if (rec_ptr_ok(in->dindirect) && read_block(in->dindirect, rec_l1) == 0) {
            for (uint32_t i = 0; i < PPB; i++) {
                uint32_t b1 = rec_l1[i];
                if (!b1) continue;
                rec_mark(b1);
                if (rec_ptr_ok(b1) && read_block(b1, rec_l2) == 0)
                    for (uint32_t j = 0; j < PPB; j++) rec_mark(rec_l2[j]);
            }
        }
    }
}

static int rec_live(const ycfs_inode_t* in) { return in->mode == YCFS_TYPE_FILE || in->mode == YCFS_TYPE_DIR; }

/* One pass over every in-use inode (found through the inode bitmap). */
static void rec_walk_all_inodes(void) {
    for (uint32_t bi = 0; bi < ibm_blocks(); bi++) {
        if (read_block(sb.inode_bitmap_block + bi, rec_ibuf) != 0) continue;
        for (uint32_t byte = 0; byte < YCFS_BLOCK_SIZE; byte++) {
            if (!rec_ibuf[byte]) continue;
            for (uint32_t bit = 0; bit < 8; bit++) {
                if (!(rec_ibuf[byte] & (1u << bit))) continue;
                uint64_t ino = (uint64_t)bi * BITS_PER_BM + byte * 8 + bit;
                if (ino == 0 || ino >= sb.total_inodes) continue;
                ycfs_inode_t in;
                if (read_inode((uint32_t)ino, &in) != 0 || !rec_live(&in)) continue;
                if (rec_first_pass) rec_info.inodes++;
                rec_own = 0;
                rec_walk_inode(&in);
                if (rec_first_pass && in.blocks_used != rec_own) {       /* the file's own count lags what it really owns */
                    in.blocks_used = rec_own;
                    write_inode((uint32_t)ino, &in);
                    rec_info.counts_fixed++;
                }
            }
        }
    }
}

static uint32_t rec_pop64(uint64_t v) {            /* bit count without libgcc */
    v = v - ((v >> 1) & 0x5555555555555555ull);
    v = (v & 0x3333333333333333ull) + ((v >> 2) & 0x3333333333333333ull);
    v = (v + (v >> 4)) & 0x0F0F0F0F0F0F0F0Full;
    return (uint32_t)((v * 0x0101010101010101ull) >> 56);
}

/* Step 1: which inodes can be reached by name from the root. Returns 0 when it cannot be done safely. */
static int rec_reachability(void) {
    if (sb.total_inodes > REC_MAX_INODES || sb.total_inodes < 2) return 0;
    for (uint32_t i = 0; i < (sb.total_inodes + 7) / 8; i++) rec_reach[i] = 0;
    uint32_t sp = 0;
    rec_stack[sp++] = 1; RSET(rec_reach, 1u);
    while (sp) {
        uint32_t n = rec_stack[--sp];
        ycfs_inode_t in;
        if (read_inode(n, &in) != 0 || in.mode != YCFS_TYPE_DIR) continue;
        for (uint64_t off = 0; off < in.size; off += YCFS_BLOCK_SIZE) {
            uint32_t chunk = (in.size - off) > YCFS_BLOCK_SIZE ? YCFS_BLOCK_SIZE : (uint32_t)(in.size - off);
            int64_t got = ycfs_read(n, off, chunk, rec_dbuf);
            if (got <= 0) break;
            for (uint32_t k = 0; k < (uint32_t)got / sizeof(ycfs_dirent_t); k++) {
                const ycfs_dirent_t* de = &((ycfs_dirent_t*)rec_dbuf)[k];
                uint32_t c = de->inode;
                if (c < 1 || c >= sb.total_inodes) continue;
                if (RB(rec_reach, c)) {
                    /* A second name for something already reached. This filesystem has no hard links, so it is the
                     * leftover of a rename cut short between "add the new name" and "remove the old one" (or a loop).
                     * Keep the first name found, drop this entry: the file is not touched. */
                    char nm[sizeof de->name + 1]; uint32_t nl = de->name_len < sizeof de->name ? de->name_len : (uint32_t)sizeof de->name;
                    for (uint32_t q = 0; q < nl; q++) nm[q] = de->name[q];
                    nm[nl] = 0;
                    if (nl && clear_dirent(n, nm) == 0) rec_info.dup_names_removed++;
                    continue;
                }
                RSET(rec_reach, c);
                if (sp >= REC_STACK) return 0;                          /* too deep / too wide: give up, change nothing */
                rec_stack[sp++] = c;
            }
        }
    }
    return 1;
}

/* Steps 2 and 4: compare the inode bitmap with reachability. mode 0 = repair the bits and count orphans, mode 1 =
 * mark the children of orphan folders (so only the top of an orphaned tree is linked), mode 2 = link the orphans. */
static uint32_t rec_inode_pass(int mode, uint32_t* lf_ino) {
    uint32_t orphans = 0;
    for (uint32_t bi = 0; bi < ibm_blocks(); bi++) {
        if (read_block(sb.inode_bitmap_block + bi, rec_ibuf) != 0) continue;
        int changed = 0;
        for (uint32_t byte = 0; byte < YCFS_BLOCK_SIZE; byte++) {
            for (uint32_t bit = 0; bit < 8; bit++) {
                uint64_t ino = (uint64_t)bi * BITS_PER_BM + byte * 8 + bit;
                if (ino == 0 || ino >= sb.total_inodes) continue;
                int inuse = (rec_ibuf[byte] >> bit) & 1, reach = (int)RB(rec_reach, (uint32_t)ino);
                if (inuse == reach) continue;
                ycfs_inode_t in;
                int ok = (read_inode((uint32_t)ino, &in) == 0) && rec_live(&in);
                if (mode == 0) {
                    if (reach && !inuse && ok) { rec_ibuf[byte] |= (uint8_t)(1u << bit); changed = 1; rec_info.inode_bits_fixed++; }
                    else if (!reach && inuse && !ok) { rec_ibuf[byte] &= (uint8_t)~(1u << bit); changed = 1; rec_info.orphans_discarded++; }
                    else if (!reach && inuse && ok) orphans++;
                } else if (!reach && inuse && ok) {
                    if (mode == 1) {
                        if (in.mode == YCFS_TYPE_DIR)
                            for (uint64_t off = 0; off < in.size; off += YCFS_BLOCK_SIZE) {
                                uint32_t chunk = (in.size - off) > YCFS_BLOCK_SIZE ? YCFS_BLOCK_SIZE : (uint32_t)(in.size - off);
                                int64_t got = ycfs_read((uint32_t)ino, off, chunk, rec_dbuf);
                                if (got <= 0) break;
                                for (uint32_t k = 0; k < (uint32_t)got / sizeof(ycfs_dirent_t); k++) {
                                    uint32_t c = ((ycfs_dirent_t*)rec_dbuf)[k].inode;
                                    if (c >= 1 && c < sb.total_inodes && c != (uint32_t)ino) RSET(rec_child, c);
                                }
                            }
                    } else if (!RB(rec_child, (uint32_t)ino)) {
                        if (*lf_ino == 0) {
                            uint32_t t; uint64_t sz;
                            if (ycfs_lookup(1, "lost+found", lf_ino, &t, &sz) != 0 && ycfs_create_impl(1, "lost+found", YCFS_TYPE_DIR, lf_ino) != 0) { *lf_ino = 0; return orphans; }
                            if (*lf_ino < sb.total_inodes) { RSET(rec_reach, *lf_ino); RSET(rec_child, *lf_ino); }   /* it has a name now: not an orphan */
                        }
                        char name[20]; int pos = 0; uint32_t v = (uint32_t)ino; char d[12]; int dn = 0;
                        name[pos++] = '#'; while (v) { d[dn++] = (char)('0' + v % 10); v /= 10; } while (dn) name[pos++] = d[--dn]; name[pos] = 0;
                        uint32_t ex, et; uint64_t es;
                        if (ycfs_lookup(*lf_ino, name, &ex, &et, &es) != 0 && append_dirent(*lf_ino, (uint32_t)ino, name, in.mode) == 0) { rec_info.orphans_relinked++; RSET(rec_reach, (uint32_t)ino); }
                        orphans++;
                        bm_flush();                                                                   /* the relink may have changed the bitmap: read it back */
                        if (read_block(sb.inode_bitmap_block + bi, rec_ibuf) != 0) return orphans;
                    }
                }
            }
        }
        if (changed) write_block(sb.inode_bitmap_block + bi, rec_ibuf);
    }
    return orphans;
}

static uint32_t rec_count_inodes(void) {           /* in-use inodes, not counting the reserved inode 0 */
    uint32_t n = 0;
    bm_flush();                                    /* anything the allocator changed must be on disk before it is read back */
    for (uint32_t bi = 0; bi < ibm_blocks(); bi++) {
        if (read_block(sb.inode_bitmap_block + bi, rec_ibuf) != 0) continue;
        for (uint32_t byte = 0; byte < YCFS_BLOCK_SIZE; byte++)
            for (uint32_t bit = 0; bit < 8; bit++) {
                uint64_t ino = (uint64_t)bi * BITS_PER_BM + byte * 8 + bit;
                if (ino >= 1 && ino < sb.total_inodes && ((rec_ibuf[byte] >> bit) & 1)) n++;
            }
    }
    return n;
}

static void ycfs_recover(void) {
    rec_info.ran = 1; rec_info.inodes = 0; rec_info.leaked_freed = 0; rec_info.remarked = 0;
    rec_info.double_claimed = 0; rec_info.bad_pointers = 0; rec_info.counter_fixed = 0;
    rec_info.orphans_relinked = 0; rec_info.orphans_discarded = 0; rec_info.inode_bits_fixed = 0; rec_info.counts_fixed = 0;
    rec_info.inode_counter_fixed = 0; rec_info.names_checked = 0; rec_info.dup_names_removed = 0;
    bm_flush(); bm_blk = 0xFFFFFFFFu;                                    /* the inode bitmap is edited directly below */

    /* 1 + 2: reachability, then the inode bitmap */
    int reach_ok = rec_reachability();
    rec_info.names_checked = reach_ok;
    if (reach_ok) rec_inode_pass(0, 0);

    /* 3: blocks */
    uint64_t used_in_data = 0;
    uint32_t lowest_freed = 0xFFFFFFFFu;
    for (uint64_t lo = 0; lo < sb.total_blocks; lo += REC_WIN) {
        uint64_t hi = lo + REC_WIN; if (hi > sb.total_blocks) hi = sb.total_blocks;
        rec_lo = (uint32_t)lo; rec_hi = (uint32_t)hi; rec_first_pass = (lo == 0);
        for (uint32_t i = 0; i < REC_WIN / 8; i++) rec_map[i] = 0;
        rec_walk_all_inodes();
        for (uint64_t b0 = lo; b0 < hi; b0 += BITS_PER_BM) {        /* b0 is a multiple of BITS_PER_BM: one bitmap block */
            if (bm_load(sb.block_bitmap_block + (uint32_t)(b0 / BITS_PER_BM)) != 0) continue;
            uint32_t nbits = (uint32_t)((hi - b0) < BITS_PER_BM ? (hi - b0) : BITS_PER_BM);
            for (uint32_t w = 0; w * 64 < nbits; w++) {
                uint64_t wb = b0 + (uint64_t)w * 64;                  /* first block this word covers */
                uint64_t act = *(uint64_t*)(bm_buf + w * 8);
                const uint8_t* mp = rec_map + ((wb - lo) >> 3);
                uint64_t exp = 0;
                for (int k = 7; k >= 0; k--) exp = (exp << 8) | mp[k];
                uint64_t vmask = ~0ull;                               /* which bits are data blocks of this disk */
                if (wb < sb.data_start_block || wb + 64 > sb.total_blocks) {
                    vmask = 0;
                    for (uint32_t k = 0; k < 64; k++) { uint64_t b = wb + k; if (b >= sb.data_start_block && b < sb.total_blocks) vmask |= 1ull << k; }
                }
                uint64_t diff = (act ^ exp) & vmask;
                if (diff) {
                    for (uint32_t k = 0; k < 64; k++) {
                        if (!(diff & (1ull << k))) continue;
                        uint32_t b = (uint32_t)(wb + k);
                        if (act & (1ull << k)) { act &= ~(1ull << k); rec_info.leaked_freed++; if (b < lowest_freed) lowest_freed = b; }
                        else                   { act |= (1ull << k);  rec_info.remarked++; }
                    }
                    *(uint64_t*)(bm_buf + w * 8) = act;
                    bm_dirty = 1;
                }
                used_in_data += rec_pop64(act & vmask);
            }
        }
        bm_flush();
    }
    uint32_t want_free = (uint32_t)((uint64_t)(sb.total_blocks - sb.data_start_block) - used_in_data);
    if (sb.free_blocks != want_free) { sb.free_blocks = want_free; rec_info.counter_fixed = 1; }
    if (lowest_freed < sb.block_hint) sb.block_hint = lowest_freed;
    sb.recovered_blocks += rec_info.leaked_freed;
    write_superblock(); sb_dirty = 0;

    /* 4 + 5: orphans, then the free-inode counter */
    if (reach_ok) {
        uint32_t orph = rec_inode_pass(0, 0);                         /* (the bits are right now: this just counts the orphans) */
        if (orph) {
            for (uint32_t i = 0; i < (sb.total_inodes + 7) / 8; i++) rec_child[i] = 0;
            uint32_t lf = 0;
            rec_inode_pass(1, &lf);
            rec_inode_pass(2, &lf);
        }
        uint32_t want_fi = sb.total_inodes - 1 - rec_count_inodes();
        if (sb.free_inodes != want_fi) { sb.free_inodes = want_fi; sb_dirty = 1; rec_info.inode_counter_fixed = 1; }
        free_flush();
    }
    ps_invalidate();
}

const ycfs_recovery_t* ycfs_recovery_info(void) { return &rec_info; }

/* One line for the system log, e.g. "unclean shutdown: freed 257 leaked block(s), 1 file(s) examined ...". Returns 0
 * (and writes nothing) when no recovery ran this boot. */
static int rec_repaired(void) {
    return rec_info.leaked_freed || rec_info.remarked || rec_info.counter_fixed || rec_info.orphans_relinked || rec_info.counts_fixed
        || rec_info.inode_bits_fixed || rec_info.orphans_discarded || rec_info.inode_counter_fixed || rec_info.dup_names_removed;
}

/* At most 61 characters: the desktop's notification text holds no more. */
const char* ycfs_recovery_note(void) {
    if (!rec_info.ran) return 0;
    if (rec_info.double_claimed || rec_info.bad_pointers) return "Disk has errors. In Terminal, type: syslog ycfs";
    if (rec_info.orphans_relinked) return "Disk repaired; some files were moved to /lost+found";
    if (rec_repaired()) return "Disk repaired. In Terminal, type: syslog ycfs";
    return "Disk checked, nothing needed repair";
}

int ycfs_recovery_summary(char* out, int cap) {
    if (!rec_info.ran || cap < 16) return 0;
    int pos = 0;
    #define RS_STR(t) do { const char* _t = (t); while (*_t && pos < cap - 1) out[pos++] = *_t++; } while (0)
    #define RS_NUM(v) do { char _d[12]; int _n = 0; uint32_t _v = (v); if (!_v) _d[_n++] = '0'; while (_v) { _d[_n++] = (char)('0' + _v % 10); _v /= 10; } while (_n && pos < cap - 1) out[pos++] = _d[--_n]; } while (0)
    RS_STR("unclean shutdown detected; freed "); RS_NUM(rec_info.leaked_freed); RS_STR(" leaked block(s), re-marked "); RS_NUM(rec_info.remarked);
    RS_STR(", "); RS_NUM(rec_info.inodes); RS_STR(" file(s)/folder(s) checked");
    if (rec_info.dup_names_removed) { RS_STR(", "); RS_NUM(rec_info.dup_names_removed); RS_STR(" leftover second name(s) removed"); }
    if (rec_info.orphans_relinked) { RS_STR(", "); RS_NUM(rec_info.orphans_relinked); RS_STR(" unnamed file(s) moved to /lost+found"); }
    if (rec_info.orphans_discarded) { RS_STR(", "); RS_NUM(rec_info.orphans_discarded); RS_STR(" stray inode bit(s) cleared"); }
    if (rec_info.inode_bits_fixed) { RS_STR(", "); RS_NUM(rec_info.inode_bits_fixed); RS_STR(" inode(s) marked used again"); }
    if (rec_info.counts_fixed) { RS_STR(", "); RS_NUM(rec_info.counts_fixed); RS_STR(" file block count(s) corrected"); }
    if (rec_info.counter_fixed || rec_info.inode_counter_fixed) RS_STR(", free counters corrected");
    if (rec_info.double_claimed) { RS_STR(", WARNING "); RS_NUM(rec_info.double_claimed); RS_STR(" block(s) claimed twice"); }
    if (rec_info.bad_pointers) { RS_STR(", WARNING "); RS_NUM(rec_info.bad_pointers); RS_STR(" bad pointer(s)"); }
    out[pos] = 0;
    #undef RS_STR
    #undef RS_NUM
    return 1;
}
uint32_t ycfs_state(void) { return sb.state; }
void ycfs_get_stats(FsStat* o) {
    uint64_t pooled = pool_acct > pool_i ? (uint64_t)(pool_acct - pool_i) : 0;   /* claimed by a running write and already subtracted, not used yet: still free */
    uint64_t fr = (uint64_t)sb.free_blocks + pooled;     /* (corrupt counters are not hidden here: fss_valid rejects them in the caller) */
    o->block_size = YCFS_BLOCK_SIZE; o->total_blocks = sb.total_blocks; o->free_blocks = fr;
    o->total_inodes = sb.total_inodes; o->free_inodes = sb.free_inodes; o->data_start = sb.data_start_block;
    o->reserved[0] = o->reserved[1] = 0;
}
uint32_t ycfs_mount_count(void) { return sb.mount_count; }
uint32_t ycfs_recovered_total(void) { return sb.recovered_blocks; }

void ycfs_shutdown_prepare(void) {
    if (!initialized) return;
    storage_lock();                    /* deliberately never released: the disk says "clean", so nothing may write */
    bm_flush();
    if (sb_dirty) { write_superblock(); sb_dirty = 0; }
    sb.state = YCFS_STATE_CLEAN;
    write_superblock();
    ata_flush_now();
}

/* Claim up to n free blocks in one go (see the pool comment above). */
static int pool_fill(uint32_t n) {
    if (n > POOL_MAX) n = POOL_MAX;
    if (n > sb.free_blocks) n = sb.free_blocks;
    pool_n = pool_i = pool_acct = 0;
    for (uint32_t k = 0; k < n; k++) {
        uint32_t b;
        if (alloc_bit(sb.block_bitmap_block, bbm_blocks(), sb.total_blocks,
                      sb.block_hint, &b, 0) != 0) break;
        pool[pool_n++] = b;
        sb.block_hint = b + 1;
    }
    if (bm_flush() != 0) { pool_n = pool_i = pool_acct = 0; return -1; }
    if (pool_n == 0) return -1;
    sb.free_blocks -= pool_n;
    pool_acct = pool_n;                 /* (no wait between these two stores: a reader never sees one without the other) */
    write_superblock();
    return 0;
}

/* Give back claimed blocks that the write did not end up using. */
static void pool_release(void) {
    for (uint32_t i = pool_i; i < pool_n; i++) free_block_num(pool[i]);
    pool_n = pool_i = pool_acct = 0;
    pool_want = 0;
    free_flush();
}

/* Strip an optional leading "/ycfs/" or bare "ycfs" prefix, matching
 * fat16's own inline convention for its "/disk/" prefix. */
static const char* strip_ycfs_prefix(const char* path) {
    if (path[0] == '/') path++;
    if (path[0]=='y'&&path[1]=='c'&&path[2]=='f'&&path[3]=='s'&&path[4]=='/') path += 5;
    else if (path[0]=='y'&&path[1]=='c'&&path[2]=='f'&&path[3]=='s'&&path[4]==0) path += 4;
    return path;
}

/* Walk all but the last "/"-separated component of `path`, returning the
 * inode of the final component's parent directory and the component's
 * own name. This is what makes real nested-directory mkdir/unlink/rename
 * possible, unlike FAT16's single flat root_find(). */
static int ycfs_perm_check(uint32_t inode_uid, uint32_t inode_gid,
                            uint16_t perm, int want) {
    uint32_t uid, gid;
    if (session_lookup(&uid, &gid) != 0) {
        /* No session recorded for this CR3 — either pre-login bootstrap
         * code (e.g. first-time account setup, which must be able to
         * write auth.dat before any login has happened) or a sys_exec'd
         * process like shell/cat that never calls sys_set_session_uid.
         * Since there's no code-signing/capability boundary yet (see
         * session.h), restricting unknown sessions doesn't add real
         * security — it only breaks legitimate pre-login writes. Default
         * to root-equivalent instead, matching this OS's behavior before
         * stage 3 existed (no checks at all) for anything that hasn't
         * explicitly logged in. */
        return 1;
    }
    if (uid == YCFS_ROOT_UID) return 1; /* root bypasses all checks */
    if (session_is_elevated()) return 1; /* youdo — session-scoped elevation */
    if (uid == inode_uid) return (perm & (want << YCFS_PERM_OWNER_SHIFT)) != 0;
    if (gid == inode_gid) return (perm & (want << YCFS_PERM_GROUP_SHIFT)) != 0;
    return (perm & want) != 0;
}

static int ycfs_check_access_impl(uint32_t inode_num, int want) {
    ycfs_inode_t inode;
    if (read_inode(inode_num, &inode) != 0) return 0;
    return ycfs_perm_check(inode.uid, inode.gid, inode.perm, want);
}

static int ycfs_resolve_parent(const char* raw_path, uint32_t* out_parent_inode, char* out_name) {
    const char* path = strip_ycfs_prefix(raw_path);
    uint32_t cur = sb.root_inode;
    char component[56];
    while (1) {
        int i = 0;
        while (path[i] && path[i] != '/' && i < 55) { component[i] = path[i]; i++; }
        component[i] = 0;
        const char* next = path + i;
        if (*next == '/') next++;
        if (*next == 0) {
            *out_parent_inode = cur;
            int k = 0; while (component[k]) { out_name[k] = component[k]; k++; } out_name[k] = 0;
            return (component[0] != 0) ? 0 : -1;
        }
        uint32_t child_inode, child_type; uint64_t child_size;
        if (ycfs_lookup(cur, component, &child_inode, &child_type, &child_size) != 0) return -1;
        if (child_type != YCFS_TYPE_DIR) return -1;
        cur = child_inode;
        path = next;
    }
}

/* Full path resolve (used by list_dir/stat on the target itself, not
 * just its parent). Empty path or "/" means the ycfs root. */
static int ycfs_resolve(const char* raw_path, uint32_t* out_inode, uint32_t* out_type, uint64_t* out_size) {
    const char* path = strip_ycfs_prefix(raw_path);
    if (path[0] == 0) {
        *out_inode = sb.root_inode;
        *out_type  = YCFS_TYPE_DIR;
        *out_size  = 0;
        return 0;
    }
    uint32_t parent; char name[56];
    if (ycfs_resolve_parent(raw_path, &parent, name) != 0) return -1;
    return ycfs_lookup(parent, name, out_inode, out_type, out_size);
}

/* Scan dir_inode's dirent stream for `name` and mark that slot unused
 * (inode = 0). Does not free the target's own inode/blocks — callers
 * that want that (ycfs_unlink) do it separately. */
static int clear_dirent(uint32_t dir_inode, const char* name) {
    ycfs_inode_t dir;
    if (read_inode(dir_inode, &dir) != 0) return -1;

    static uint8_t dirbuf[YCFS_BLOCK_SIZE];
    uint64_t remaining = dir.size, offset = 0;
    while (remaining > 0) {
        uint32_t chunk = remaining > YCFS_BLOCK_SIZE ? YCFS_BLOCK_SIZE : (uint32_t)remaining;
        int64_t n = ycfs_read(dir_inode, offset, chunk, dirbuf);
        if (n <= 0) break;
        uint32_t entries = (uint32_t)n / sizeof(ycfs_dirent_t);
        ycfs_dirent_t* ents = (ycfs_dirent_t*)dirbuf;
        for (uint32_t i = 0; i < entries; i++) {
            if (ents[i].inode == 0) continue;
            int match = 1;
            for (int k = 0; k < 56; k++) {
                if (ents[i].name[k] != name[k]) { match = 0; break; }
                if (ents[i].name[k] == 0) break;
            }
            if (match) {
                ents[i].inode = 0;
                ycfs_write(dir_inode, offset + (uint64_t)i * sizeof(ycfs_dirent_t),
                           sizeof(ycfs_dirent_t), &ents[i]);
                return 0;
            }
        }
        offset    += n;
        remaining -= (uint64_t)n;
    }
    return -1;
}

static int ycfs_mkdir_impl(const char* path) {
    if (!initialized) return -1;
    uint32_t parent; char name[56];
    if (ycfs_resolve_parent(path, &parent, name) != 0) return -1;
    if (!ycfs_check_access(parent, YCFS_WANT_W)) return -1;
    uint32_t new_inode;
    return ycfs_create(parent, name, YCFS_TYPE_DIR, &new_inode);
}

/* ---- shrinking files ---- */

/* Free every data block of `inode` at logical index >= keep, and every
 * pointer block that ends up empty. Adjusts blocks_used; the caller
 * persists the inode and calls free_flush(). */
static void trunc_blocks(ycfs_inode_t* inode, uint32_t keep) {
    static uint32_t top[PPB], leaf[PPB];

    for (uint32_t i = keep; i < YCFS_DIRECT_BLOCKS; i++) {
        if (inode->direct[i]) {
            free_block_num(inode->direct[i]);
            inode->direct[i] = 0;
            if (inode->blocks_used) inode->blocks_used--;
        }
    }

    if (inode->indirect) {
        uint32_t first = keep > YCFS_DIRECT_BLOCKS ? keep - YCFS_DIRECT_BLOCKS : 0;
        if (read_block(inode->indirect, top) == 0) {
            int dirty = 0, left = 0;
            for (uint32_t j = 0; j < PPB; j++) {
                if (!top[j]) continue;
                if (j >= first) {
                    free_block_num(top[j]); top[j] = 0; dirty = 1;
                    if (inode->blocks_used) inode->blocks_used--;
                } else left = 1;
            }
            if (!left) {
                free_block_num(inode->indirect); inode->indirect = 0;
                if (inode->blocks_used) inode->blocks_used--;
            } else if (dirty) write_block(inode->indirect, top);
        }
    }

    if (inode->dindirect) {
        uint32_t base  = YCFS_DIRECT_BLOCKS + PPB;
        uint32_t first = keep > base ? keep - base : 0;
        if (read_block(inode->dindirect, top) == 0) {
            int rdirty = 0, rleft = 0;
            for (uint32_t a = 0; a < PPB; a++) {
                if (!top[a]) continue;
                uint32_t a_start = a * PPB;
                if (a_start + PPB <= first) { rleft = 1; continue; }   /* wholly kept */
                if (read_block(top[a], leaf) != 0) { rleft = 1; continue; }
                uint32_t lstart = first > a_start ? first - a_start : 0;
                int ldirty = 0, lleft = 0;
                for (uint32_t b = 0; b < PPB; b++) {
                    if (!leaf[b]) continue;
                    if (b >= lstart) {
                        free_block_num(leaf[b]); leaf[b] = 0; ldirty = 1;
                        if (inode->blocks_used) inode->blocks_used--;
                    } else lleft = 1;
                }
                if (!lleft) {
                    free_block_num(top[a]); top[a] = 0; rdirty = 1;
                    if (inode->blocks_used) inode->blocks_used--;
                } else {
                    rleft = 1;
                    if (ldirty) write_block(top[a], leaf);
                }
            }
            if (!rleft) {
                free_block_num(inode->dindirect); inode->dindirect = 0;
                if (inode->blocks_used) inode->blocks_used--;
            } else if (rdirty) write_block(inode->dindirect, top);
        }
    }
    ps_invalidate();   /* freed pointer blocks must not be served from cache */
}

/* Cut a file down to new_size bytes (no-op if it is not larger). */
static int ycfs_truncate(uint32_t inode_num, uint64_t new_size) {
    ycfs_inode_t inode;
    if (read_inode(inode_num, &inode) != 0) return -1;
    if (new_size >= inode.size) return 0;

    uint32_t keep = (uint32_t)((new_size + YCFS_BLOCK_SIZE - 1) / YCFS_BLOCK_SIZE);
    uint32_t rem  = (uint32_t)(new_size % YCFS_BLOCK_SIZE);
    if (rem) {
        /* Zero the stale tail of the last kept block so a later write past
         * the end can never expose old data. */
        uint32_t phys;
        static uint8_t tb[YCFS_BLOCK_SIZE];
        if (bmap(&inode, keep - 1, 0, &phys) == 0 && phys && read_block(phys, tb) == 0) {
            for (uint32_t i = rem; i < YCFS_BLOCK_SIZE; i++) tb[i] = 0;
            write_block(phys, tb);
        }
    }
    inode.size = new_size;
    { uint64_t now = fs_now(); if (now) inode.mtime = now; }
    trunc_blocks(&inode, keep);
    if (write_inode(inode_num, &inode) != 0) return -1;
    free_flush();
    return 0;
}

/* 1 if the directory has no live entries. */
static int dir_is_empty(uint32_t dir_inode) {
    ycfs_inode_t dir;
    if (read_inode(dir_inode, &dir) != 0) return 0;
    static uint8_t eb[YCFS_BLOCK_SIZE];
    uint64_t off = 0;
    while (off < dir.size) {
        uint32_t chunk = dir.size - off > YCFS_BLOCK_SIZE ? YCFS_BLOCK_SIZE : (uint32_t)(dir.size - off);
        int64_t n = ycfs_read(dir_inode, off, chunk, eb);
        if (n <= 0) break;
        for (uint32_t i = 0; i + sizeof(ycfs_dirent_t) <= (uint32_t)n; i += sizeof(ycfs_dirent_t))
            if (((ycfs_dirent_t*)(eb + i))->inode != 0) return 0;
        off += (uint64_t)n;
    }
    return 1;
}

/* The checks of an unlink, with no side effect: the parent and name, the inode (and a copy of it for the block-freeing half). */
static int unlink_check(const char* path, uint32_t* parent, char* name, uint32_t* target_inode, ycfs_inode_t* ti, int* have_inode) {
    if (ycfs_resolve_parent(path, parent, name) != 0) return -1;
    if (!ycfs_check_access(*parent, YCFS_WANT_W)) return -1;

    uint32_t target_type; uint64_t target_size;
    if (ycfs_lookup(*parent, name, target_inode, &target_type, &target_size) != 0) return -1;

    /* Never orphan a directory's contents: removing a non-empty directory
     * must be done child by child (the file manager does this). */
    if (target_type == YCFS_TYPE_DIR && !dir_is_empty(*target_inode)) return -1;

    *have_inode = (read_inode(*target_inode, ti) == 0);
    return 0;
}

/* Release the data and pointer blocks. Part of the unlink's transaction: only bitmap blocks change (pointer blocks are
 * just read), so even a very large file takes few of them. The caller commits. */
static void unlink_free_blocks(const ycfs_inode_t* ti) {
    static uint32_t l1[PPB], l2[PPB];
    for (int i = 0; i < YCFS_DIRECT_BLOCKS; i++)
        if (ti->direct[i]) free_block_num(ti->direct[i]);
    if (ti->indirect) {
        if (read_block(ti->indirect, l1) == 0)
            for (uint32_t i = 0; i < PPB; i++)
                if (l1[i]) free_block_num(l1[i]);
        free_block_num(ti->indirect);
    }
    if (ti->dindirect) {
        if (read_block(ti->dindirect, l1) == 0) {
            for (uint32_t i = 0; i < PPB; i++) {
                if (!l1[i]) continue;
                if (read_block(l1[i], l2) == 0)
                    for (uint32_t j = 0; j < PPB; j++)
                        if (l2[j]) free_block_num(l2[j]);
                free_block_num(l1[i]);
            }
        }
        free_block_num(ti->dindirect);
    }
    ps_invalidate();   /* freed pointer blocks must not be served from cache */
}

static int ycfs_unlink_impl(const char* path) {
    if (!initialized) return -1;
    uint32_t parent, target_inode; char name[56];
    ycfs_inode_t ti; int have_inode;
    if (unlink_check(path, &parent, name, &target_inode, &ti, &have_inode) != 0) return -1;

    txn_begin();
    if (clear_dirent(parent, name) != 0) { txn_abort(); return -1; }
    free_inode_num(target_inode);
    if (have_inode) unlink_free_blocks(&ti);
    return txn_commit();
}

/* Delete up to UNLINK_MANY_MAX paths (files or empty folders) in one go, as one transaction: a folder's entries, the
 * folder's inode, the bitmaps and the superblock are changed by every delete, so they cost one write for the whole list
 * instead of one per file. A list too large for one transaction is committed in parts, each file whole in one of them.
 * Returns how many paths, counted from the start of the list, were removed; the next one (if any) was refused, exactly
 * as ycfs_unlink would refuse it, and nothing after it was touched. */
#define UNLINK_MANY_MAX 32
/* Could the next delete overflow the transaction? It may dirty every block of the block bitmap (32 of them on a 4 GB
 * volume) and about four others, so count the others that are already held and keep room for the whole bitmap. */
static int tx_nearly_full(void) {
    uint32_t maps = sb.block_bitmap_blocks ? sb.block_bitmap_blocks : 1;
    uint32_t others = 0;
    for (int i = 0; i < batch_n; i++) if (batch_blk[i] < sb.block_bitmap_block || batch_blk[i] >= sb.block_bitmap_block + maps) others++;
    return others + maps + 4 > TX_MAX;
}
static int ycfs_unlink_many_impl(const char* const* paths, int n) {
    if (n <= 0) return 0;
    if (!initialized) return -1;
    if (n > UNLINK_MANY_MAX) n = UNLINK_MANY_MAX;
    static ycfs_inode_t ti;
    int k = 0, done = 0;
    txn_begin();
    while (k < n) {
        uint32_t parent, ino; char name[56]; int have;
        if (tx_nearly_full() && k > done) {                /* leave room for the next one */
            if (txn_commit() != 0) return done;
            done = k; txn_begin();
        }
        if (unlink_check(paths[k], &parent, name, &ino, &ti, &have) != 0) break;
        if (clear_dirent(parent, name) != 0) break;
        free_inode_num(ino);
        if (have) unlink_free_blocks(&ti);
        k++;
    }
    return txn_commit() == 0 ? k : done;
}

static int ycfs_rename_impl(const char* old_path, const char* new_path) {
    if (!initialized) return -1;
    uint32_t old_parent; char old_name[56];
    if (ycfs_resolve_parent(old_path, &old_parent, old_name) != 0) return -1;
    uint32_t new_parent; char new_name[56];
    if (ycfs_resolve_parent(new_path, &new_parent, new_name) != 0) return -1;
    if (!ycfs_check_access(old_parent, YCFS_WANT_W)) return -1;
    if (!ycfs_check_access(new_parent, YCFS_WANT_W)) return -1;

    uint32_t target_inode, target_type; uint64_t target_size;
    if (ycfs_lookup(old_parent, old_name, &target_inode, &target_type, &target_size) != 0) return -1;

    uint32_t existing_inode, existing_type; uint64_t existing_size;
    if (ycfs_lookup(new_parent, new_name, &existing_inode, &existing_type, &existing_size) == 0)
        return -1; /* destination already exists */

    /* A directory can't be moved into its own subtree (it would vanish
     * from the namespace, taking everything under it along). */
    if (target_type == YCFS_TYPE_DIR) {
        const char* a = old_path; const char* b = new_path;
        while (*a && *a == *b) { a++; b++; }
        if (*a == 0 && (*b == '/' || *b == 0)) return -1;
    }

    txn_begin();
    if (append_dirent(new_parent, target_inode, new_name, target_type) != 0) { txn_abort(); return -1; }
    if (clear_dirent(old_parent, old_name) != 0) { txn_abort(); return -1; }
    return txn_commit();
}

/* Returns 0 and fills uid_out/gid_out/perm_out on success. */
static int ycfs_get_owner_impl(const char* path, uint32_t* uid_out, uint32_t* gid_out, uint16_t* perm_out) {
    if (!initialized) return -1;
    uint32_t inode, type; uint64_t size;
    if (ycfs_resolve(path, &inode, &type, &size) != 0) return -1;
    ycfs_inode_t ti;
    if (read_inode(inode, &ti) != 0) return -1;
    if (uid_out)  *uid_out  = ti.uid;
    if (gid_out)  *gid_out  = ti.gid;
    if (perm_out) *perm_out = ti.perm;
    return 0;
}

/* chmod — only the file's owner, root, or an elevated (youdo) session
 * may change its permission bits. Matches real POSIX chmod semantics
 * (owner-or-root), extended with youdo as a root-equivalent. */
static int ycfs_chmod_impl(const char* path, uint16_t perm) {
    if (!initialized) return -1;
    uint32_t inode, type; uint64_t size;
    if (ycfs_resolve(path, &inode, &type, &size) != 0) return -1;
    ycfs_inode_t ti;
    if (read_inode(inode, &ti) != 0) return -1;

    uint32_t caller_uid = YCFS_ROOT_UID, caller_gid = YCFS_ROOT_GID;
    session_lookup(&caller_uid, &caller_gid); /* leaves root defaults on failure */
    int allowed = (caller_uid == YCFS_ROOT_UID) || session_is_elevated() || (caller_uid == ti.uid);
    if (!allowed) return -1;

    ti.perm = perm & 0777;
    txn_begin();
    if (write_inode(inode, &ti) != 0) { txn_abort(); return -1; }
    return txn_commit();
}

/* chown — root or an elevated (youdo) session only. Real POSIX chown
 * restricts this to root even for the file's own owner (prevents
 * giving away files to dodge disk-quota accounting); no reason to be
 * looser here. Sets both uid and gid together, matching this OS's
 * uid==gid private-group convention (see mkycfs.py / auth_create_user). */
static int ycfs_chown_impl(const char* path, uint32_t new_uid, uint32_t new_gid) {
    if (!initialized) return -1;
    uint32_t inode, type; uint64_t size;
    if (ycfs_resolve(path, &inode, &type, &size) != 0) return -1;

    uint32_t caller_uid = YCFS_ROOT_UID, caller_gid = YCFS_ROOT_GID;
    session_lookup(&caller_uid, &caller_gid);
    int allowed = (caller_uid == YCFS_ROOT_UID) || session_is_elevated();
    if (!allowed) return -1;

    ycfs_inode_t ti;
    if (read_inode(inode, &ti) != 0) return -1;
    ti.uid = new_uid;
    ti.gid = new_gid;
    txn_begin();
    if (write_inode(inode, &ti) != 0) { txn_abort(); return -1; }
    return txn_commit();
}

static int ycfs_stat_impl(const char* path, uint32_t* size_out, uint8_t* is_dir_out) {
    if (!initialized) return -1;
    uint32_t inode, type; uint64_t size;
    if (ycfs_resolve(path, &inode, &type, &size) != 0) return -1;
    if (size_out)   *size_out   = (uint32_t)size;
    if (is_dir_out) *is_dir_out = (type == YCFS_TYPE_DIR) ? 1 : 0;
    return 0;
}

static int ycfs_list_dir_impl(const char* path, ycfs_entry_t* entries, int max_entries) {
    if (!initialized) return -1;
    uint32_t dir_inode, dir_type; uint64_t dir_size_unused;
    if (ycfs_resolve(path, &dir_inode, &dir_type, &dir_size_unused) != 0) return -1;
    if (dir_type != YCFS_TYPE_DIR) return -1;
    if (!ycfs_check_access(dir_inode, YCFS_WANT_R)) return -1;

    ycfs_inode_t dir;
    if (read_inode(dir_inode, &dir) != 0) return -1;

    int count = 0;
    static uint8_t dirbuf[YCFS_BLOCK_SIZE];
    uint64_t remaining = dir.size, offset = 0;
    while (remaining > 0 && count < max_entries) {
        uint32_t chunk = remaining > YCFS_BLOCK_SIZE ? YCFS_BLOCK_SIZE : (uint32_t)remaining;
        int64_t n = ycfs_read(dir_inode, offset, chunk, dirbuf);
        if (n <= 0) break;
        uint32_t entries_in_block = (uint32_t)n / sizeof(ycfs_dirent_t);
        ycfs_dirent_t* ents = (ycfs_dirent_t*)dirbuf;
        for (uint32_t i = 0; i < entries_in_block && count < max_entries; i++) {
            if (ents[i].inode == 0) continue;
            ycfs_inode_t child;
            if (read_inode(ents[i].inode, &child) != 0) continue;
            int k = 0; while (ents[i].name[k] && k < 31) { entries[count].name[k] = ents[i].name[k]; k++; }
            entries[count].name[k] = 0;
            entries[count].size   = (uint32_t)child.size;
            entries[count].is_dir = (child.mode == YCFS_TYPE_DIR) ? 1 : 0;
            count++;
        }
        offset    += n;
        remaining -= (uint64_t)n;
    }
    return count;
}

/* Same walk as ycfs_list_dir_impl, with the 64-bit size and the time stamps. A file that has no created time
 * (made before the field existed) reports ctime 0. */
static int ycfs_list_dir3_impl(const char* path, ycfs_entry3_t* entries, int max_entries, int skip) {
    if (!initialized) return -1;
    if (skip < 0) skip = 0;
    uint32_t dir_inode, dir_type; uint64_t dir_size_unused;
    if (ycfs_resolve(path, &dir_inode, &dir_type, &dir_size_unused) != 0) return -1;
    if (dir_type != YCFS_TYPE_DIR) return -1;
    if (!ycfs_check_access(dir_inode, YCFS_WANT_R)) return -1;

    ycfs_inode_t dir;
    if (read_inode(dir_inode, &dir) != 0) return -1;

    int count = 0;
    static uint8_t dirbuf3[YCFS_BLOCK_SIZE];
    uint64_t remaining = dir.size, offset = 0;
    while (remaining > 0 && count < max_entries) {
        uint32_t chunk = remaining > YCFS_BLOCK_SIZE ? YCFS_BLOCK_SIZE : (uint32_t)remaining;
        int64_t n = ycfs_read(dir_inode, offset, chunk, dirbuf3);
        if (n <= 0) break;
        uint32_t entries_in_block = (uint32_t)n / sizeof(ycfs_dirent_t);
        ycfs_dirent_t* ents = (ycfs_dirent_t*)dirbuf3;
        for (uint32_t i = 0; i < entries_in_block && count < max_entries; i++) {
            if (ents[i].inode == 0) continue;
            ycfs_inode_t child;
            if (read_inode(ents[i].inode, &child) != 0) continue;
            if (skip > 0) { skip--; continue; }
            ycfs_entry3_t* e = &entries[count];
            int k = 0; while (ents[i].name[k] && k < 31) { e->name[k] = ents[i].name[k]; k++; }
            while (k < 32) { e->name[k] = 0; k++; }
            e->size   = (child.mode == YCFS_TYPE_DIR) ? 0 : child.size;
            e->mtime  = child.mtime;
            e->ctime  = child.ctime;
            e->is_dir = (child.mode == YCFS_TYPE_DIR) ? 1 : 0;
            for (int q = 0; q < 7; q++) e->pad[q] = 0;
            count++;
        }
        offset    += n;
        remaining -= (uint64_t)n;
    }
    return count;
}

/* Create the file if it doesn't already exist (respecting the full path,
 * unlike sys_savefile's basename-only fat16_create fallback — this is
 * what lets YCFS actually honor subdirectories here), then overwrite its
 * content from offset 0. */
static int64_t ycfs_savefile_impl(const char* path, const void* buf, uint32_t size) {
    if (!initialized) return -1;
    uint32_t parent; char name[56];
    if (ycfs_resolve_parent(path, &parent, name) != 0) return -1;

    uint32_t inode, type; uint64_t existing_size;
    if (ycfs_lookup(parent, name, &inode, &type, &existing_size) != 0) {
        if (!ycfs_check_access(parent, YCFS_WANT_W)) return -1;
        if (ycfs_create(parent, name, YCFS_TYPE_FILE, &inode) != 0) return -1;
    } else {
        if (type != YCFS_TYPE_FILE) return -1;     /* never write file data into a directory */
        if (!ycfs_check_access(inode, YCFS_WANT_W)) return -1;
    }
    int64_t w = ycfs_write(inode, 0, size, buf);
    /* Overwriting with something shorter must shrink the file, otherwise
     * the old tail survives past the new end. */
    if (w != (int64_t)size) return -1;
    if (existing_size > size && ycfs_truncate(inode, size) != 0) return -1;
    return w;
}

/* The kernel's own root-folder files. No permission check: the writer is whichever process happens to be running. */
static int64_t ycfs_save_system_impl(const char* name, const void* buf, uint32_t size) {
    if (!initialized) return -1;
    uint32_t inode, type; uint64_t existing_size = 0;
    if (ycfs_lookup(sb.root_inode, name, &inode, &type, &existing_size) != 0) {
        if (ycfs_create(sb.root_inode, name, YCFS_TYPE_FILE, &inode) != 0) return -1;
        existing_size = 0;
    } else if (type != YCFS_TYPE_FILE) return -1;
    ycfs_inode_t ni;
    if (read_inode(inode, &ni) != 0) return -1;
    if (ni.uid != YCFS_ROOT_UID || ni.gid != YCFS_ROOT_GID || ni.perm != 0644) {
        ni.uid = YCFS_ROOT_UID; ni.gid = YCFS_ROOT_GID; ni.perm = 0644;
        if (write_inode(inode, &ni) != 0) return -1;
    }
    int64_t w = ycfs_write(inode, 0, size, buf);
    if (w != (int64_t)size) return -1;
    if (existing_size > size && ycfs_truncate(inode, size) != 0) return -1;
    return w;
}

/* Write a piece of a file: offset 0 creates the file (or empties an
 * existing one, keeping its owner and permissions); later pieces append at
 * the given offset. This is what lets the file manager copy files of any
 * size in chunks instead of needing the whole file in memory. */
static int64_t ycfs_write_chunk_impl(const char* path, uint64_t offset, const void* buf, uint32_t len) {
    if (!initialized) return -1;
    uint32_t parent; char name[56];
    if (ycfs_resolve_parent(path, &parent, name) != 0) return -1;

    uint32_t inode, type; uint64_t existing_size = 0;
    if (ycfs_lookup(parent, name, &inode, &type, &existing_size) != 0) {
        existing_size = 0;
        if (offset != 0) return -1;                 /* continuing a file that is not there */
        if (!ycfs_check_access(parent, YCFS_WANT_W)) return -1;
        if (ycfs_create(parent, name, YCFS_TYPE_FILE, &inode) != 0) return -1;
    } else {
        if (type != YCFS_TYPE_FILE) return -1;
        if (!ycfs_check_access(inode, YCFS_WANT_W)) return -1;
    }
    /* The first piece replaces the old contents: written first, then the old tail is cut, so that no block of the
     * old file is handed out again inside this transaction. */
    int64_t w = ycfs_write(inode, offset, len, buf);
    if (w != (int64_t)len) return -1;
    if (offset == 0 && existing_size > len && ycfs_truncate(inode, len) != 0) return -1;
    return w;
}

/* Path-based read, mirroring ycfs_savefile's shape. Resolves the full
 * path (not just its parent, since there's no write/create fallback
 * needed here) and reads up to max_size bytes from offset 0. Returns
 * the number of bytes read, or -1 if the path doesn't resolve to a
 * file. */
static int64_t ycfs_read_file_impl(const char* path, void* buf, uint32_t max_size) {
    if (!initialized) return -1;
    uint32_t inode, type; uint64_t size;
    if (ycfs_resolve(path, &inode, &type, &size) != 0) return -1;
    if (type != YCFS_TYPE_FILE) return -1;
    return ycfs_read(inode, 0, max_size, buf);
}

/* =========================================================================
 * Storage lock: every public entry point serialises on the storage mutex, so two processes
 * can never be inside the filesystem at once -- even though either may sleep (waiting for the
 * disk) in the middle. The lock is recursive, so these functions can call each other.
 * ========================================================================= */
int64_t ycfs_read(uint32_t inode_num, uint64_t offset, uint32_t size, void* buf) {
    storage_lock();
    int64_t r = ycfs_read_impl(inode_num, offset, size, buf);
    storage_unlock();
    return r;
}
int ycfs_lookup(uint32_t dir_inode, const char* name,
                uint32_t* out_inode, uint32_t* out_type, uint64_t* out_size) {
    storage_lock();
    int r = ycfs_lookup_impl(dir_inode, name, out_inode, out_type, out_size);
    storage_unlock();
    return r;
}
uint64_t ycfs_dma_scratch_lba(void) {
    if (!initialized || tx_broken || sb.journal_num_blocks < 2) return 0;       /* a stuck journal must be kept */
    storage_lock();
    uint64_t first = YCFS_START_LBA + (uint64_t)(sb.journal_start_block + 1) * SECTORS_PER_BLOCK;   /* block 0 stays */
    uint64_t end = YCFS_START_LBA + (uint64_t)(sb.journal_start_block + sb.journal_num_blocks) * SECTORS_PER_BLOCK;
    uint64_t lba = (first + 255) & ~255ull;
    if (lba + 256 > end || read_block(sb.journal_start_block, tx_blk.b) != 0 || tx_blk.h.magic != 0) lba = 0;
    storage_unlock();
    return lba;
}
int ycfs_journal_self_test(void) {
    storage_lock();
    int r = ycfs_journal_self_test_impl();
    storage_unlock();
    return r;
}
/* A write on its own is atomic; a very long one is atomic piece by piece (the count returned says how far it got).
 * Inside another transaction it is simply part of that one. */
int64_t ycfs_write(uint32_t inode_num, uint64_t offset, uint32_t size, const void* buf) {
    storage_lock();
    int64_t r;
    if (tx_depth) r = ycfs_write_impl(inode_num, offset, size, buf);
    else {
        uint32_t done = 0;
        r = 0;
        do {
            uint32_t n = size - done > WRITE_TX_BYTES ? WRITE_TX_BYTES : size - done;
            txn_begin();
            if (ycfs_write_impl(inode_num, offset + done, n, (const uint8_t*)buf + done) != (int64_t)n) { txn_abort(); r = -1; break; }
            if (txn_commit() != 0) { r = -1; break; }
            done += n;
        } while (done < size);
        if (r == 0 || done) r = (int64_t)done;
    }
    storage_unlock();
    return r;
}
int ycfs_create(uint32_t dir_inode, const char* name, uint32_t type, uint32_t* out_inode) {
    storage_lock();
    int r = ycfs_create_impl(dir_inode, name, type, out_inode);
    storage_unlock();
    return r;
}
int ycfs_check_access(uint32_t inode_num, int want) {
    storage_lock();
    int r = ycfs_check_access_impl(inode_num, want);
    storage_unlock();
    return r;
}
int ycfs_mkdir(const char* path) {
    storage_lock();
    int r = ycfs_mkdir_impl(path);
    storage_unlock();
    return r;
}
int ycfs_unlink(const char* path) {
    storage_lock();
    int r = ycfs_unlink_impl(path);
    storage_unlock();
    return r;
}
int ycfs_unlink_many(const char* const* paths, int n) {
    storage_lock();
    int r = ycfs_unlink_many_impl(paths, n);
    storage_unlock();
    return r;
}
int ycfs_rename(const char* old_path, const char* new_path) {
    storage_lock();
    int r = ycfs_rename_impl(old_path, new_path);
    storage_unlock();
    return r;
}
int ycfs_get_owner(const char* path, uint32_t* uid_out, uint32_t* gid_out, uint16_t* perm_out) {
    storage_lock();
    int r = ycfs_get_owner_impl(path, uid_out, gid_out, perm_out);
    storage_unlock();
    return r;
}
int ycfs_chmod(const char* path, uint16_t perm) {
    storage_lock();
    int r = ycfs_chmod_impl(path, perm);
    storage_unlock();
    return r;
}
int ycfs_chown(const char* path, uint32_t new_uid, uint32_t new_gid) {
    storage_lock();
    int r = ycfs_chown_impl(path, new_uid, new_gid);
    storage_unlock();
    return r;
}
int ycfs_stat(const char* path, uint32_t* size_out, uint8_t* is_dir_out) {
    storage_lock();
    int r = ycfs_stat_impl(path, size_out, is_dir_out);
    storage_unlock();
    return r;
}
int ycfs_list_dir(const char* path, ycfs_entry_t* entries, int max_entries) {
    storage_lock();
    int r = ycfs_list_dir_impl(path, entries, max_entries);
    storage_unlock();
    return r;
}
int ycfs_list_dir3(const char* path, ycfs_entry3_t* entries, int max_entries, int skip) {
    storage_lock();
    int r = ycfs_list_dir3_impl(path, entries, max_entries, skip);
    storage_unlock();
    return r;
}
int64_t ycfs_savefile(const char* path, const void* buf, uint32_t size) {
    storage_lock();
    txn_begin();                                     /* create, contents and length: all or nothing */
    int64_t r = ycfs_savefile_impl(path, buf, size);
    if (r < 0) txn_abort();
    else if (txn_commit() != 0) r = -1;
    storage_unlock();
    return r;
}
int64_t ycfs_save_system(const char* name, const void* buf, uint32_t size) {
    storage_lock();
    txn_begin();                                     /* create, contents and length: all or nothing */
    int64_t r = ycfs_save_system_impl(name, buf, size);
    if (r < 0) txn_abort();
    else if (txn_commit() != 0) r = -1;
    storage_unlock();
    return r;
}
int64_t ycfs_write_chunk(const char* path, uint64_t offset, const void* buf, uint32_t len) {
    storage_lock();
    txn_begin();                                     /* create, contents and length: all or nothing */
    int64_t r = ycfs_write_chunk_impl(path, offset, buf, len);
    if (r < 0) txn_abort();
    else if (txn_commit() != 0) r = -1;
    storage_unlock();
    return r;
}
int64_t ycfs_read_file(const char* path, void* buf, uint32_t max_size) {
    storage_lock();
    int64_t r = ycfs_read_file_impl(path, buf, max_size);
    storage_unlock();
    return r;
}

/* =========================================================================
 * The file calls behind SYS_FS (kernel/fsapi.h): by inode, with errno values.
 * ========================================================================= */

/* parent folder and last name of a full path; a name that would be cut short is refused */
static int fs_split(const char* path, uint32_t* parent, char* name) {
    int n = 0;
    for (const char* p = strip_ycfs_prefix(path); *p; p++) {
        n = *p == '/' ? 0 : n + 1;
        if (n > FS_NAME_MAX) return -FSE_NAMETOOLONG;
    }
    return ycfs_resolve_parent(path, parent, name) == 0 ? 0 : -FSE_NOENT;
}

static int fs_open_impl(const char* path, int flags, int mode, uint32_t* out) {
    if (!initialized) return -FSE_IO;
    int write = (flags & FSO_ACCMODE) != 0;
    uint32_t parent = 0, ino, type; uint64_t size; char name[56];
    if (strip_ycfs_prefix(path)[0] == 0) { ino = sb.root_inode; type = YCFS_TYPE_DIR; }
    else {
        int r = fs_split(path, &parent, name);
        if (r) return r;
        if (ycfs_lookup(parent, name, &ino, &type, &size) != 0) {
            if (!(flags & FSO_CREAT)) return -FSE_NOENT;
            if (!ycfs_check_access(parent, YCFS_WANT_W)) return -FSE_ACCES;
            txn_begin();
            ycfs_inode_t ni;
            if (ycfs_create(parent, name, YCFS_TYPE_FILE, &ino) != 0 || read_inode(ino, &ni) != 0) { txn_abort(); return -FSE_NOSPC; }
            ni.perm = (uint16_t)(mode & 0755);
            if (write_inode(ino, &ni) != 0) { txn_abort(); return -FSE_IO; }
            if (txn_commit() != 0) return -FSE_IO;
            *out = ino;
            return 0;
        }
        if ((flags & FSO_CREAT) && (flags & FSO_EXCL)) return -FSE_EXIST;
    }
    if (type == YCFS_TYPE_DIR && write) return -FSE_ISDIR;
    if (type != YCFS_TYPE_DIR && (flags & FSO_DIRECTORY)) return -FSE_NOTDIR;
    if ((flags & FSO_ACCMODE) != FSO_WRONLY && !ycfs_check_access(ino, YCFS_WANT_R)) return -FSE_ACCES;
    if (write && !ycfs_check_access(ino, YCFS_WANT_W)) return -FSE_ACCES;
    if (write && (flags & FSO_TRUNC)) {
        txn_begin();
        if (ycfs_truncate(ino, 0) != 0) { txn_abort(); return -FSE_IO; }
        if (txn_commit() != 0) return -FSE_IO;
    }
    *out = ino;
    return 0;
}

static int fs_lookup_impl(const char* path, uint32_t* ino) {
    if (!initialized) return -FSE_IO;
    if (strip_ycfs_prefix(path)[0] == 0) { *ino = sb.root_inode; return 0; }
    uint32_t parent, type; uint64_t size; char name[56];
    int r = fs_split(path, &parent, name);
    if (r) return r;
    return ycfs_lookup(parent, name, ino, &type, &size) == 0 ? 0 : -FSE_NOENT;
}

static int fs_stat_impl(uint32_t ino, fs_stat_t* out) {
    ycfs_inode_t in;
    if (!initialized || read_inode(ino, &in) != 0) return -FSE_IO;
    out->size = in.mode == YCFS_TYPE_DIR ? 0 : in.size;
    out->mtime = in.mtime; out->ctime = in.ctime;
    out->ino = ino;
    out->mode = (in.mode == YCFS_TYPE_DIR ? FS_MODE_DIR : FS_MODE_FILE) | (in.perm & 0777);
    out->uid = in.uid; out->gid = in.gid;
    out->blocks = in.blocks_used; out->pad = 0;
    return 0;
}

/* zeros from the end of the file towards `to`, at most FS_IO_MAX of them: 0 = there, -EAGAIN = not yet */
static int fs_fill(uint32_t ino, uint64_t size, uint64_t to) {
    static const uint8_t zeros[16384];
    uint32_t done = 0;
    while (size < to && done < FS_IO_MAX) {
        uint32_t n = to - size > sizeof(zeros) ? (uint32_t)sizeof(zeros) : (uint32_t)(to - size);
        if (ycfs_write(ino, size, n, zeros) != (int64_t)n) return -FSE_NOSPC;
        size += n; done += n;
    }
    return size < to ? -FSE_AGAIN : 0;
}

static int64_t fs_write_impl(uint32_t ino, uint64_t off, const void* buf, uint32_t len) {
    fs_stat_t st;
    int r = fs_stat_impl(ino, &st);
    if (r) return r;
    if (!len) return 0;
    if (off >= FS_FILE_MAX) return -FSE_FBIG;
    if (len > FS_FILE_MAX - off) len = (uint32_t)(FS_FILE_MAX - off);
    if (off > st.size && (r = fs_fill(ino, st.size, off)) != 0) return r;
    int64_t w = ycfs_write(ino, off, len, buf);
    return w > 0 ? w : -FSE_NOSPC;
}

static int fs_truncate_impl(uint32_t ino, uint64_t len) {
    fs_stat_t st;
    int r = fs_stat_impl(ino, &st);
    if (r) return r;
    if (len > FS_FILE_MAX) return -FSE_FBIG;
    if (len > st.size) return fs_fill(ino, st.size, len);
    txn_begin();
    if (ycfs_truncate(ino, len) != 0) { txn_abort(); return -FSE_IO; }
    return txn_commit() == 0 ? 0 : -FSE_IO;
}

/* like ycfs_list_dir3, with whole names */
static int fs_readdir_impl(const char* path, fs_dirent_t* out, int max, int skip) {
    if (!initialized) return -FSE_IO;
    uint32_t dir_inode, type; uint64_t unused;
    if (ycfs_resolve(path, &dir_inode, &type, &unused) != 0) return -FSE_NOENT;
    if (type != YCFS_TYPE_DIR) return -FSE_NOTDIR;
    if (!ycfs_check_access(dir_inode, YCFS_WANT_R)) return -FSE_ACCES;
    ycfs_inode_t dir;
    if (read_inode(dir_inode, &dir) != 0) return -FSE_IO;
    static uint8_t dirbuf[YCFS_BLOCK_SIZE];
    uint64_t remaining = dir.size, offset = 0;
    int count = 0;
    while (remaining > 0 && count < max) {
        uint32_t chunk = remaining > YCFS_BLOCK_SIZE ? YCFS_BLOCK_SIZE : (uint32_t)remaining;
        int64_t n = ycfs_read(dir_inode, offset, chunk, dirbuf);
        if (n <= 0) break;
        ycfs_dirent_t* ents = (ycfs_dirent_t*)dirbuf;
        for (uint32_t i = 0; i < (uint32_t)n / sizeof(ycfs_dirent_t) && count < max; i++) {
            if (ents[i].inode == 0) continue;
            if (skip > 0) { skip--; continue; }
            fs_dirent_t* e = &out[count++];
            e->ino = ents[i].inode;
            e->is_dir = ents[i].file_type == YCFS_TYPE_DIR;
            int k = 0; while (k < FS_NAME_MAX && ents[i].name[k]) { e->name[k] = ents[i].name[k]; k++; }
            while (k < (int)sizeof(e->name)) e->name[k++] = 0;
        }
        offset += (uint64_t)n;
        remaining -= (uint64_t)n;
    }
    return count;
}

#define LOCKED(type, call) do { storage_lock(); type r_ = (call); storage_unlock(); return r_; } while (0)
int ycfs_fs_open(const char* path, int flags, int mode, uint32_t* ino)     { LOCKED(int, fs_open_impl(path, flags, mode, ino)); }
int ycfs_fs_lookup(const char* path, uint32_t* ino)                        { LOCKED(int, fs_lookup_impl(path, ino)); }
int ycfs_fs_stat(uint32_t ino, fs_stat_t* out)                             { LOCKED(int, fs_stat_impl(ino, out)); }
int64_t ycfs_fs_write(uint32_t ino, uint64_t off, const void* buf, uint32_t len) { LOCKED(int64_t, fs_write_impl(ino, off, buf, len)); }
int ycfs_fs_truncate(uint32_t ino, uint64_t len)                           { LOCKED(int, fs_truncate_impl(ino, len)); }
int ycfs_fs_readdir(const char* path, fs_dirent_t* out, int max, int skip) { LOCKED(int, fs_readdir_impl(path, out, max, skip)); }
