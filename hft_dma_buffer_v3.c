// HFT educational price-comparison DMA control driver, v3
// Linux 3.18 / Cyclone V; optional explicit CSR read, NO FPGA register writes.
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
#include <asm/dma-mapping.h>

#define HFT_BUF_SIZE 4096
#define HFT_XFER_SIZE 16
#define HFT_LANES 8

#define HFT_LW_PHYS 0xFF200000UL
#define HFT_LW_SIZE  0x1000
#define HFT_READER_CSR 0x200
#define HFT_WRITER_CSR 0x240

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

/* A dry-run correctness check of a single 16-byte synthetic price vector.
 * It does not simulate FPGA timing or write FPGA registers. */
static int hft_validate_vector(void)
{
    static const u16 expected_prices[HFT_LANES] =
        {9950, 10000, 10125, 9000, 11000, 10000, 9999, 10001};
    unsigned int i;
    const u8 *bytes = input_cpu;
    if (hft_validate_descriptors())
        return -EINVAL;
    for (i = 0; i < HFT_LANES; i++) {
        u16 price = (u16)bytes[2*i] | ((u16)bytes[2*i+1] << 8);
        if (price != expected_prices[i])
            return -EINVAL;
    }
    inputs_validated = true;
    validations++;
    return 0;
}

static ssize_t control_read(struct file *file, char __user *buf,
                            size_t count, loff_t *pos)
{
    char report[1400];
    int n, ret;
    unsigned long long in, out;
    mutex_lock(&hft_lock);
    ret = hft_validate_descriptors();
    if (ret)
        goto out;
    in = (unsigned long long)input_dma;
    out = (unsigned long long)output_dma;
    n = scnprintf(report, sizeof(report),
        "HFT DMA KERNEL CONTROLLER v3\n"
        "State: STAGING / CSR PROBE ONLY (hardware DMA disabled)\n"
        "Input DMA:  0x%08llx\n"
        "Output DMA: 0x%08llx\n"
        "Transfer length: %u bytes\n"
        "Reader descriptor: %08llx 00000000 00000010 80000000\n"
        "Writer descriptor: 00000000 %08llx 00000010 80000000\n"
        "Address and alignment validation: PASS\n"
        "Synthetic input validation: %s\n"
        "Successful validation requests: %lu\n"
        "Hardware DMA: DISABLED (no descriptor writes in this build)\n"
        "CSR probe: %s (requests: %lu)\n"
        "Reader CSR status/control/fill: %08x / %08x / %08x\n"
        "Writer CSR status/control/fill: %08x / %08x / %08x\n"
        "Commands: VERIFY ; PROBE (PROBE only after FPGA and bridge verification)\n",
        in, out, (unsigned int)HFT_XFER_SIZE, in, out,
        inputs_validated ? "PASS" : "NOT RUN / INPUT CHANGED", validations,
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
    /* No RUN/GO command exists in this build. */
    mutex_lock(&hft_lock);
    if (!strcmp(command, "VERIFY\n") || !strcmp(command, "VERIFY"))
        ret = hft_validate_vector();
    else if (!strcmp(command, "PROBE\n") || !strcmp(command, "PROBE"))
        ret = hft_probe_csrs();
    else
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
    pr_info("HFT DMA v3: staging-only coherent input=%pad output=%pad\n", &input_dma, &output_dma);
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
    pr_info("HFT DMA v3: buffers released\n");
}
module_init(hft_dma_buffer_init);
module_exit(hft_dma_buffer_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("HFT FPGA DMA coherent-buffer staging and explicit CSR probing; HW DMA disabled");
