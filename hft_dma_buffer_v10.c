// HFT educational price-comparison DMA control driver, v10
// Linux 3.18 / Cyclone V; optional explicit CSR read, experimental DMA execution, explicitly gated at module load.
// PROBE requires the user to verify the running FPGA image before requesting MMIO reads.
#include <linux/module.h>
#include <linux/init.h>
#include <linux/platform_device.h>
#include <linux/dma-mapping.h>
#include <linux/miscdevice.h>
#include <linux/fs.h>
#include <linux/uaccess.h>
#include <linux/string.h>
#include <linux/err.h>
#include <linux/mutex.h>
#include <linux/types.h>
#include <linux/io.h>
#include <linux/delay.h>
#include <linux/jiffies.h>
#include <linux/kernel.h>
#include <asm/dma-mapping.h>

#define HFT_BUF_SIZE 4096
#define HFT_XFER_SIZE 16
#define HFT_LANES 8

#define HFT_LW_PHYS 0xFF200000UL
#define HFT_LW_SIZE  0x1000
#define HFT_READER_CSR 0x200
#define HFT_WRITER_CSR 0x240
#define HFT_READER_DESC 0x220
#define HFT_WRITER_DESC 0x260
#define HFT_WRITER_RESP 0x280
#define HFT_CSR_BUSY 0x1
#define HFT_CSR_RESETTING 0x40
#define HFT_CSR_RESET_DISPATCHER 0x2
#define HFT_RESET_TIMEOUT_MS 100U
#define HFT_CSR_STOPPED 0x20
#define HFT_CSR_RESPONSE_EMPTY 0x8
#define HFT_CSR_FILL 0x08
#define HFT_CSR_RESP_FILL 0x0C
#define HFT_GO 0x80000000U
#define HFT_TIMEOUT_MS 100U
/* Experimental execution requires BOTH module parameter and explicit RUN.
 * Default false; never auto-executes or issues descriptor MMIO writes. */
#define HFT_ENABLE_HW 1
static bool enable_run;
/* Keep default one-shot; enable a small bounded batch explicitly. */
static unsigned int max_runs = 1;
module_param(max_runs, uint, 0400);
MODULE_PARM_DESC(max_runs, "Maximum successful transfers per load; 1..1000, default 1");
/* Workaround for observed 16-bit byte ordering in the physical DMA stream.
 * Keep false by default until exact FPGA configuration is verified. */
static bool swap_io;
module_param(swap_io, bool, 0400);
MODULE_PARM_DESC(swap_io, "Swap each 16-bit input before DMA and decode output as big-endian (default false)");
module_param(enable_run, bool, 0400);
MODULE_PARM_DESC(enable_run, "Allow experimental FPGA-to-DDR DMA RUN (default false)");

static struct platform_device *hft_pdev;
static void *input_cpu;
static void *output_cpu;
static dma_addr_t input_dma;
static dma_addr_t output_dma;
static u64 hft_dma_mask = DMA_BIT_MASK(32);
static DEFINE_MUTEX(hft_lock);
static bool inputs_validated;
static unsigned long validations;
static unsigned long probes;
static bool probe_success;
static u32 reader_status, writer_status, reader_control, writer_control;
static u32 reader_fill, writer_fill;
static unsigned long runs, failures;
static bool fatal_hardware_fault __maybe_unused;
static char last_run[88] = "not attempted";
static u32 last_response_bytes;
static u32 last_response_flags;
static u32 last_response_count;
static u32 last_reader_status;
static u32 last_writer_status;
static bool response_seen;
static unsigned long reset_attempts;
static u32 snapshot_reader, snapshot_writer, snapshot_reader_fill;
static u32 snapshot_writer_fill, snapshot_writer_responses;

/* Read-only snapshot for failure diagnosis. Do not access the response slave. */
static void hft_snapshot(u8 __iomem *io)
{
    snapshot_reader = readl(io + HFT_READER_CSR);
    snapshot_writer = readl(io + HFT_WRITER_CSR);
    snapshot_reader_fill = readl(io + HFT_READER_CSR + HFT_CSR_FILL);
    snapshot_writer_fill = readl(io + HFT_WRITER_CSR + HFT_CSR_FILL);
    snapshot_writer_responses = readl(io + HFT_WRITER_CSR + HFT_CSR_RESP_FILL);
}

/* Reset only when both mSGDMA engines are already confirmed idle and
 * both descriptor FIFOs and writer response FIFO are empty. Never attempt
 * recovery/reset from an uncertain or timed-out transaction. This tests
 * whether a clean dispatcher state is needed before a second descriptor. */
static int hft_reset_dispatchers_after_completion(u8 __iomem *io)
{
    unsigned long deadline;
    u32 r, w;

    hft_snapshot(io);
    if (snapshot_reader != 0x2 || snapshot_writer != 0xa ||
        snapshot_reader_fill || snapshot_writer_fill ||
        snapshot_writer_responses)
        return -EBUSY;

    reset_attempts++;
    writel(HFT_CSR_RESET_DISPATCHER, io + HFT_READER_CSR + 4);
    writel(HFT_CSR_RESET_DISPATCHER, io + HFT_WRITER_CSR + 4);
    /* Read back the CSR to flush posted bridge writes. */
    (void)readl(io + HFT_WRITER_CSR + 4);

    deadline = jiffies + msecs_to_jiffies(HFT_RESET_TIMEOUT_MS);
    for (;;) {
        r = readl(io + HFT_READER_CSR);
        w = readl(io + HFT_WRITER_CSR);
        if (!(r & (HFT_CSR_BUSY | HFT_CSR_RESETTING)) &&
            !(w & (HFT_CSR_BUSY | HFT_CSR_RESETTING)))
            break;
        if (time_after_eq(jiffies, deadline)) {
            hft_snapshot(io);
            return -ETIMEDOUT;
        }
        udelay(10);
    }
    hft_snapshot(io);
    if (snapshot_reader != 0x2 || snapshot_writer != 0xa ||
        snapshot_reader_fill || snapshot_writer_fill ||
        snapshot_writer_responses)
        return -EIO;
    pr_info("HFT DMA v10: idle dispatcher reset completed before next transfer (count=%lu)\n", reset_attempts);
    return 0;
}

/* Only invoked by PROBE. Never touches a DMA descriptor slave. */
static int hft_probe_csrs(void)
{
    void __iomem *base;
    u8 __iomem *io;

    /* Call only after FPGA fabric programming and LW bridge confirmation. */
    base = ioremap(HFT_LW_PHYS, HFT_LW_SIZE);
    if (!base)
        return -ENOMEM;
    io = (u8 __iomem *)base;
    reader_control = readl(io + HFT_READER_CSR + 0x04);
    reader_fill = readl(io + HFT_READER_CSR + 0x08);
    reader_status = readl(io + HFT_READER_CSR + 0x00);
    writer_control = readl(io + HFT_WRITER_CSR + 0x04);
    writer_fill = readl(io + HFT_WRITER_CSR + 0x08);
    writer_status = readl(io + HFT_WRITER_CSR + 0x00);
    iounmap(base);
    probe_success = true;
    probes++;
    return 0;
}

static int hft_validate_descriptors(void);

/* IMPORTANT: even a finite software timeout cannot recover a stalled MMIO write.
 * Only run with the exact programmed SOF, validated module parameters, and a
 * recoverable/fully backed-up SD-card setup. Never touch descriptor slaves
 * without an explicit RUN command and enable_run=1 on module insertion. */
#if HFT_ENABLE_HW
static int hft_run_once(void)
{
    void __iomem *base;
    u8 __iomem *io;
    unsigned long deadline;
    u32 rs, ws, bytes, response_flags, response_count;
    u16 actual;
    u16 expected[HFT_LANES];
    unsigned int i;
    int ret = -EIO;

    if (!enable_run)
        return -EACCES;
    if (fatal_hardware_fault || runs >= max_runs)
        return -EBUSY;
    if (!inputs_validated || hft_validate_descriptors())
        return -EINVAL;
    if (!probe_success || reader_status != 0x2 || writer_status != 0xa)
        return -EAGAIN;
    /* Both descriptors demand 16-byte aligned, nonoverlapping 32-bit DMA addrs. */
    if ((input_dma & 15) || (output_dma & 15))
        return -EINVAL;

    base = ioremap(HFT_LW_PHYS, HFT_LW_SIZE);
    if (!base)
        return -ENOMEM;
    io = (u8 __iomem *)base;

    rs = readl(io + HFT_READER_CSR);
    ws = readl(io + HFT_WRITER_CSR);
    if (rs != 0x2 || ws != 0xa ||
        readl(io + HFT_READER_CSR + HFT_CSR_FILL) ||
        readl(io + HFT_WRITER_CSR + HFT_CSR_FILL) ||
        readl(io + HFT_WRITER_CSR + HFT_CSR_RESP_FILL)) {
        ret = -EBUSY;
        goto out;
    }

    /* First RUN follows the known-good v9 sequence without reset.
     * For later RUNs reset both idle dispatchers before submitting fresh
     * descriptors. The previously completed response was already popped.
     * Hold a module reference so uncertain reset results cannot free the
     * coherent buffers. */
    if (runs > 0) {
        if (!try_module_get(THIS_MODULE)) {
            ret = -ENODEV;
            goto out;
        }
        ret = hft_reset_dispatchers_after_completion(io);
        if (ret) {
            strlcpy(last_run, "dispatcher rearm failed; reboot required", sizeof(last_run));
            goto uncertain;
        }
        module_put(THIS_MODULE);
    }

    /* Preserve the original input price vector for dynamic decision checking,
     * before the byte-order workaround changes its memory representation. */
    for (i = 0; i < HFT_LANES; i++) {
        u8 *p = input_cpu;
        u16 price = (u16)p[2*i] | ((u16)p[2*i+1] << 8);
        expected[i] = price < 10000 ? 1 : (price > 10000 ? 2 : 0);
    }

    /* Clear per-transaction response fields; never report a previous
     * successful completion as the completion of the current RUN. */
    response_seen = false;
    last_response_bytes = 0;
    last_response_flags = 0;
    last_response_count = 0;
    last_reader_status = 0;
    last_writer_status = 0;

    /* Hold a module reference before the first descriptor commit. If the
     * hardware does not complete unambiguously, keep DMA memory pinned. */
    if (!try_module_get(THIS_MODULE)) {
        ret = -ENODEV;
        goto out;
    }
    /* The first physical transfer showed a 16-bit byte reversal in both
     * directions. This optional workaround does not alter the FPGA image.
     * Verify input before applying it; multiple RUNs require max_runs > 1.
     */
    if (swap_io) {
        u8 *p = input_cpu;
        for (i = 0; i < HFT_XFER_SIZE; i += 2) {
            u8 tmp = p[i];
            p[i] = p[i + 1];
            p[i + 1] = tmp;
        }
    }
    memset(output_cpu, 0xa5, HFT_XFER_SIZE);
    wmb();

    /* Avalon-MM 128-bit descriptor, 4 individual 32-bit byte-enabled writes.
     * GO at word 3/bit 127 commits the descriptor to each dispatcher.
     * Queue writer first so it can accept the reader's stream. */
    writel(0,                 io + HFT_WRITER_DESC + 0);
    writel((u32)output_dma,   io + HFT_WRITER_DESC + 4);
    writel(HFT_XFER_SIZE,     io + HFT_WRITER_DESC + 8);
    wmb();
    writel(HFT_GO,           io + HFT_WRITER_DESC + 12);

    writel((u32)input_dma,    io + HFT_READER_DESC + 0);
    writel(0,                 io + HFT_READER_DESC + 4);
    writel(HFT_XFER_SIZE,     io + HFT_READER_DESC + 8);
    wmb();
    writel(HFT_GO,           io + HFT_READER_DESC + 12);

    /* Never read the response slave before it is nonempty: its Avalon-MM
     * waitrequest remains asserted on an empty response FIFO. */
    deadline = jiffies + msecs_to_jiffies(HFT_TIMEOUT_MS);
    for (;;) {
        rs = readl(io + HFT_READER_CSR);
        ws = readl(io + HFT_WRITER_CSR);
        response_count = readl(io + HFT_WRITER_CSR + HFT_CSR_RESP_FILL);
        if ((rs | ws) & HFT_CSR_STOPPED) {
            ret = -EIO;
            strlcpy(last_run, "dispatcher stopped; reboot required", sizeof(last_run));
            hft_snapshot(io);
            goto uncertain;
        }
        if (response_count != 0 && !(ws & HFT_CSR_RESPONSE_EMPTY))
            break;
        if (time_after_eq(jiffies, deadline)) {
            ret = -ETIMEDOUT;
            strlcpy(last_run, "DMA timed out; reboot required", sizeof(last_run));
            hft_snapshot(io);
            goto uncertain;
        }
        udelay(10);
    }

    hft_snapshot(io);
    /* response_block.v: read word 0 first (actual bytes), then word 1
     * (error bits[7:0], early termination bit[8]). Reading word 1 with
     * byte-enable[3] POPS exactly one response entry. */
    bytes = readl(io + HFT_WRITER_RESP + 0);
    response_flags = readl(io + HFT_WRITER_RESP + 4);
    last_response_bytes = bytes;
    last_response_flags = response_flags;
    last_response_count = response_count;
    last_reader_status = rs;
    last_writer_status = ws;
    response_seen = true;
    pr_info("HFT DMA v10: response bytes=%u flags=0x%08x count=0x%08x reader=0x%08x writer=0x%08x\n",
            bytes, response_flags, response_count, rs, ws);
    /* PACKET_ENABLE=0 for this write master. Intel mSGDMA specifies that
     * response.actual_bytes_transferred is only meaningful for packet
     * transfers; a value of zero is normal for non-packet writes.
     * The response entry (done strobe), zero flags, and exact 16-byte
     * output comparison are the completion/correctness criteria here.
     */
    if (response_flags & 0x1ff) {
        ret = -EIO;
        strlcpy(last_run, "DMA response error flags; reboot required", sizeof(last_run));
        goto uncertain;
    }

    /* A writer response validates the write master's stream completion.
     * With coherent allocations, direct CPU reads need no cache sync. */
    for (i = 0; i < HFT_LANES; i++) {
        u8 *b = output_cpu;
        actual = swap_io ? (((u16)b[i*2] << 8) | b[i*2+1])
                         : ((u16)b[i*2] | ((u16)b[i*2+1] << 8));
        if (actual != expected[i]) {
            ret = -EIO;
            strlcpy(last_run, "FPGA output mismatch (DMA completed)", sizeof(last_run));
            failures++;
            /* Output mismatch: stop further transfers in this module load. */
            fatal_hardware_fault = true;
            goto completed;
        }
    }
    runs++;
    /* Completed response + correct data: next request may be attempted.
     * Every subsequent request must pass a fresh HW idle/FIFO check. */
    strlcpy(last_run, "PASS: 8 FPGA-produced decisions", sizeof(last_run));
    ret = 0;
completed:
    /* Completion/response is confirmed; release module reference. */
    module_put(THIS_MODULE);
    goto out;
uncertain:
    fatal_hardware_fault = true;
    failures++;
    /* Retain self-reference until reboot; rmmod must not free DMA buffers. */
out:
    iounmap(base);
    return ret;
}
#endif

static ssize_t input_read(struct file *file, char __user *buf,
                          size_t count, loff_t *pos)
{
    ssize_t ret;
    mutex_lock(&hft_lock);
    ret = simple_read_from_buffer(buf, count, pos, input_cpu, HFT_BUF_SIZE);
    mutex_unlock(&hft_lock);
    return ret;
}

static ssize_t input_write(struct file *file, const char __user *buf,
                           size_t count, loff_t *pos)
{
    size_t n;
    ssize_t ret;
    mutex_lock(&hft_lock);
    /* Never modify coherent input memory after an uncertain DMA outcome. */
    if (fatal_hardware_fault) {
        ret = -EBUSY;
        goto out;
    }
    if (*pos < 0) {
        ret = -EINVAL;
        goto out;
    }
    if (*pos >= HFT_BUF_SIZE) {
        ret = -ENOSPC;
        goto out;
    }
    n = min_t(size_t, count, HFT_BUF_SIZE - (size_t)*pos);
    if (copy_from_user((char *)input_cpu + *pos, buf, n)) {
        ret = -EFAULT;
        goto out;
    }
    *pos += n;
    inputs_validated = false;
    ret = n;
out:
    mutex_unlock(&hft_lock);
    return ret;
}

static ssize_t output_read(struct file *file, char __user *buf,
                           size_t count, loff_t *pos)
{
    ssize_t ret;
    mutex_lock(&hft_lock);
    ret = simple_read_from_buffer(buf, count, pos, output_cpu, HFT_BUF_SIZE);
    mutex_unlock(&hft_lock);
    return ret;
}

static int hft_validate_descriptors(void)
{
    u64 in = (u64)input_dma;
    u64 out = (u64)output_dma;
    if (!hft_pdev || !input_cpu || !output_cpu)
        return -ENODEV;
    if ((in & 15) || (out & 15) ||
        in > 0xffffffffULL || out > 0xffffffffULL ||
        HFT_XFER_SIZE > HFT_BUF_SIZE ||
        (in < out + HFT_BUF_SIZE && out < in + HFT_BUF_SIZE))
        return -EINVAL;
    return 0;
}

/* Allow any eight 16-bit prices for a single controlled DMA transaction.
 * This is input validation, not a prediction of the FPGA output. */
static int hft_validate_vector(void)
{
    unsigned int i;
    const u8 *bytes = input_cpu;
    if (hft_validate_descriptors())
        return -EINVAL;
    /* Every 16-bit value is valid; access all eight lanes explicitly. */
    for (i = 0; i < HFT_LANES; i++) {
        u16 price = (u16)bytes[2*i] | ((u16)bytes[2*i+1] << 8);
        (void)price;
    }
    inputs_validated = true;
    validations++;
    return 0;
}

static ssize_t control_read(struct file *file, char __user *buf,
                            size_t count, loff_t *pos)
{
    static char report[1536]; /* protected by hft_lock */
    int n, ret;
    unsigned long long in, out;
    mutex_lock(&hft_lock);
    ret = hft_validate_descriptors();
    if (ret)
        goto out;
    in = (unsigned long long)input_dma;
    out = (unsigned long long)output_dma;
    n = scnprintf(report, sizeof(report),
        "HFT DMA KERNEL CONTROLLER v10\n"
        "State: CONTROL PREPARED / EXPERIMENTAL RUN\n"
        "Input DMA:  0x%08llx\n"
        "Output DMA: 0x%08llx\n"
        "Transfer length: %u bytes\n"
        "Reader descriptor: %08llx 00000000 00000010 80000000\n"
        "Writer descriptor: 00000000 %08llx 00000010 80000000\n"
        "Address and alignment validation: PASS\n"
        "Input vector validation: %s\n"
        "Successful validation requests: %lu\n"
        "Hardware DMA: %s (enable_run=%u)\n"
        "Input/output byte workaround: %s (swap_io=%u)\n"
        "Last hardware result: %s\n"
        "Writer response captured: %s\n"
        "Writer response bytes (packet-only field): %u ; flags: 0x%08x ; fill: 0x%08x\n"
        "Completion status reader: 0x%08x ; writer: 0x%08x\n"
        "Live snapshot reader/writer: 0x%08x / 0x%08x\n"
        "Live descriptor fill reader/writer, response fill: %u / %u / %u\n"
        "Idle reset attempts: %lu\n"
        "Successful hardware runs: %lu ; failures: %lu ; max_runs: %u\n"
        "CSR probe: %s (requests: %lu)\n"
        "Reader CSR status/control/fill: %08x / %08x / %08x\n"
        "Writer CSR status/control/fill: %08x / %08x / %08x\n"
        "Commands: VERIFY ; PROBE ; RUN (requires enable_run=1)\n",
        in, out, (unsigned int)HFT_XFER_SIZE, in, out,
        inputs_validated ? "PASS" : "NOT RUN / INPUT CHANGED", validations,
        enable_run ? "EXPLICITLY ARMED" : "DISABLED BY DEFAULT", (unsigned int)enable_run,
        swap_io ? "ON" : "OFF", (unsigned int)swap_io,
        last_run,
        response_seen ? "YES" : "NO",
        last_response_bytes, last_response_flags, last_response_count,
        last_reader_status, last_writer_status,
        snapshot_reader, snapshot_writer,
        snapshot_reader_fill, snapshot_writer_fill, snapshot_writer_responses,
        reset_attempts,
        runs, failures, max_runs,
        probe_success ? "READ SUCCESS" : "NOT REQUESTED", probes,
        reader_status, reader_control, reader_fill,
        writer_status, writer_control, writer_fill);
    ret = simple_read_from_buffer(buf, count, pos, report, n);
out:
    mutex_unlock(&hft_lock);
    return ret;
}

static ssize_t control_write(struct file *file, const char __user *buf,
                             size_t count, loff_t *pos)
{
    char command[16];
    int ret;
    if (!count || count >= sizeof(command))
        return -EINVAL;
    if (copy_from_user(command, buf, count))
        return -EFAULT;
    command[count] = '\0';
    /* RUN is refused unless the compile-time hardware safety gate is enabled. */
    mutex_lock(&hft_lock);
    if (!strcmp(command, "VERIFY\n") || !strcmp(command, "VERIFY"))
        ret = hft_validate_vector();
    else if (!strcmp(command, "PROBE\n") || !strcmp(command, "PROBE"))
        ret = hft_probe_csrs();
    else if (!strcmp(command, "RUN\n") || !strcmp(command, "RUN")) {
#if HFT_ENABLE_HW
        ret = hft_run_once();
#else
        ret = -EACCES;
#endif
    } else
        ret = -EOPNOTSUPP;
    mutex_unlock(&hft_lock);
    if (ret)
        return ret;
    return count;
}

static const struct file_operations control_fops = {
    .owner = THIS_MODULE,
    .read = control_read,
    .write = control_write,
    .llseek = default_llseek,
};
static const struct file_operations input_fops = {
    .owner = THIS_MODULE,
    .read = input_read,
    .write = input_write,
    .llseek = default_llseek,
};
static const struct file_operations output_fops = {
    .owner = THIS_MODULE,
    .read = output_read,
    .llseek = default_llseek,
};
static struct miscdevice control_misc = {
    .minor = MISC_DYNAMIC_MINOR, .name = "hft_dma_ctl",
    .fops = &control_fops, .mode = 0600,
};
static struct miscdevice input_misc = {
    .minor = MISC_DYNAMIC_MINOR, .name = "hft_dma_in",
    .fops = &input_fops, .mode = 0600,
};
static struct miscdevice output_misc = {
    .minor = MISC_DYNAMIC_MINOR, .name = "hft_dma_out",
    .fops = &output_fops, .mode = 0600,
};

static int __init hft_dma_buffer_init(void)
{
    struct device *dev;
    int ret;
    if (!max_runs || max_runs > 1000)
        return -EINVAL;
    hft_pdev = platform_device_register_simple("hft-dma-buffer-test", -1, NULL, 0);
    if (IS_ERR(hft_pdev))
        return PTR_ERR(hft_pdev);
    dev = &hft_pdev->dev;
    dev->dma_mask = &hft_dma_mask;
    dev->coherent_dma_mask = DMA_BIT_MASK(32);
    input_cpu = dma_alloc_coherent(dev, HFT_BUF_SIZE, &input_dma, GFP_KERNEL);
    if (!input_cpu) { ret = -ENOMEM; goto err_device; }
    output_cpu = dma_alloc_coherent(dev, HFT_BUF_SIZE, &output_dma, GFP_KERNEL);
    if (!output_cpu) { ret = -ENOMEM; goto err_input; }
    memset(input_cpu, 0, HFT_BUF_SIZE);
    memset(output_cpu, 0, HFT_BUF_SIZE);
    ret = hft_validate_descriptors();
    if (ret) goto err_output;
    ret = misc_register(&input_misc);
    if (ret) goto err_output;
    ret = misc_register(&output_misc);
    if (ret) goto err_input_misc;
    ret = misc_register(&control_misc);
    if (ret) goto err_output_misc;
    pr_info("HFT DMA v10: controlled execution coherent input=%pad output=%pad\n", &input_dma, &output_dma);
    return 0;
err_output_misc:
    misc_deregister(&output_misc);
err_input_misc:
    misc_deregister(&input_misc);
err_output:
    dma_free_coherent(dev, HFT_BUF_SIZE, output_cpu, output_dma);
err_input:
    dma_free_coherent(dev, HFT_BUF_SIZE, input_cpu, input_dma);
err_device:
    platform_device_unregister(hft_pdev);
    return ret;
}

static void __exit hft_dma_buffer_exit(void)
{
    struct device *dev = &hft_pdev->dev;
    misc_deregister(&control_misc);
    misc_deregister(&output_misc);
    misc_deregister(&input_misc);
    dma_free_coherent(dev, HFT_BUF_SIZE, output_cpu, output_dma);
    dma_free_coherent(dev, HFT_BUF_SIZE, input_cpu, input_dma);
    platform_device_unregister(hft_pdev);
    pr_info("HFT DMA v10: buffers released\n");
}
module_init(hft_dma_buffer_init);
module_exit(hft_dma_buffer_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("HFT FPGA DMA v10 experimental execution; module-load gate off by default");
