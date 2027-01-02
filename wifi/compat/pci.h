/* the bus: a device comes from host.c, which speaks to the kernel we run on */
#pragma once
struct device { void *drv; bool wake; }; struct kobject { int x; }; struct pci_bus { struct pci_dev *self; }; struct pci_device_id { u32 vendor, device, subv, subd, class, mask; kernel_ulong_t driver_data; };
struct pci_dev { struct device dev; u16 vendor, device, subsystem_vendor, subsystem_device; u8 revision; int irq; struct pci_bus *bus; irqreturn_t (*hard)(int, void *), (*soft)(int, void *); void *who; }; struct dev_pm_ops { int (*suspend)(struct device *), (*resume)(struct device *); };
struct device_driver { const struct dev_pm_ops *pm; }; struct pci_driver { const char *name; const struct pci_device_id *id_table; int (*probe)(struct pci_dev *, const struct pci_device_id *); void (*remove)(struct pci_dev *); struct device_driver driver; };
#define PCI_DEVICE(v, d) .vendor = (v), .device = (d)
#define PCI_ANY_ID 0xffffffffu
#define PCI_VENDOR_ID_REALTEK 0x10ec
#define module_pci_driver(d) struct pci_driver *the_driver = &d
#define SIMPLE_DEV_PM_OPS(n, s, r) const struct dev_pm_ops n = { 0 }
#define DEFINE_SIMPLE_DEV_PM_OPS SIMPLE_DEV_PM_OPS
int host_cfg(bool write, unsigned off, unsigned size, u32 *v); void *host_bar(int n, size_t *len); void *dma_get(size_t n, dma_addr_t *at); void dma_put(void *p, size_t n); dma_addr_t dma_in(void *p, size_t n, bool to_dev); void dma_out(dma_addr_t a, size_t n);
static inline int pci_read_config_byte(struct pci_dev *d, int o, u8 *v) { (void)d; u32 x = 0; int r = host_cfg(false, (unsigned)o, 1, &x); *v = (u8)x; return r; } static inline int pci_read_config_word(struct pci_dev *d, int o, u16 *v) { (void)d; u32 x = 0; int r = host_cfg(false, (unsigned)o, 2, &x); *v = (u16)x; return r; } static inline int pci_read_config_dword(struct pci_dev *d, int o, u32 *v) { (void)d; return host_cfg(false, (unsigned)o, 4, v); } static inline int pci_write_config_byte(struct pci_dev *d, int o, u8 v) { (void)d; u32 x = v; return host_cfg(true, (unsigned)o, 1, &x); } static inline int pci_write_config_word(struct pci_dev *d, int o, u16 v) { (void)d; u32 x = v; return host_cfg(true, (unsigned)o, 2, &x); } static inline int pci_write_config_dword(struct pci_dev *d, int o, u32 v) { (void)d; return host_cfg(true, (unsigned)o, 4, &v); }
int pci_find_ext_capability(struct pci_dev *d, int id); int pcie_capability_read_word(struct pci_dev *d, int o, u16 *v); int pcie_capability_set_word(struct pci_dev *d, int o, u16 v);
#define PCI_EXT_CAP_ID_L1SS 0x1e
#define PCI_L1SS_CTL1 8
#define PCI_L1SS_CTL1_L1SS_MASK 0xf
#define PCI_EXP_LNKCTL 16
#define PCI_EXP_LNKCTL_ASPM_L1 2
#define PCI_EXP_LNKCTL_CLKREQ_EN 0x100
#define PCI_EXP_DEVCTL2 40
#define PCI_EXP_DEVCTL2_COMP_TMOUT_DIS 0x10
#define PCI_IRQ_LEGACY 1
#define PCI_IRQ_INTX 1
#define PCI_IRQ_MSI 2
#define PCI_IRQ_MSIX 4
#define IRQF_SHARED 0x80
#define IRQ_NONE 0
#define IRQ_HANDLED 1
#define IRQ_WAKE_THREAD 2
static inline int pci_enable_device(struct pci_dev *d) { (void)d; return 0; } static inline void pci_disable_device(struct pci_dev *d) { (void)d; } static inline int pci_request_regions(struct pci_dev *d, const char *n) { (void)d; (void)n; return 0; } static inline void pci_release_regions(struct pci_dev *d) { (void)d; } void pci_set_master(struct pci_dev *d);
static inline void pci_set_drvdata(struct pci_dev *d, void *p) { d->dev.drv = p; } static inline void *pci_get_drvdata(struct pci_dev *d) { return d->dev.drv; } static inline void *dev_get_drvdata(const struct device *d) { return d->drv; } static inline void device_set_wakeup_enable(struct device *d, bool e) { d->wake = e; }
static inline unsigned long pci_resource_len(struct pci_dev *d, int b) { (void)d; size_t n = 0; host_bar(b, &n); return n; } static inline void *pci_iomap(struct pci_dev *d, int b, unsigned long n) { (void)d; (void)n; size_t l; return host_bar(b, &l); } static inline void pci_iounmap(struct pci_dev *d, void *p) { (void)d; (void)p; }
static inline int pci_alloc_irq_vectors(struct pci_dev *d, unsigned a, unsigned b, unsigned f) { (void)d; (void)a; (void)b; (void)f; return 1; } static inline void pci_free_irq_vectors(struct pci_dev *d) { (void)d; } static inline int pci_irq_vector(struct pci_dev *d, unsigned n) { (void)n; return d->irq; }
static inline int devm_request_threaded_irq(struct device *dv, int irq, irqreturn_t (*h)(int, void *), irqreturn_t (*t)(int, void *), unsigned long f, const char *n, void *w) { (void)irq; (void)f; (void)n; struct pci_dev *d = container_of(dv, struct pci_dev, dev); d->hard = h; d->soft = t; d->who = w; return 0; } static inline void devm_free_irq(struct device *dv, int irq, void *w) { (void)irq; (void)w; struct pci_dev *d = container_of(dv, struct pci_dev, dev); d->hard = d->soft = NULL; }
#define synchronize_irq(n) ((void)(n))
#define DMA_TO_DEVICE 1
#define DMA_FROM_DEVICE 2
#define DMA_BIT_MASK(n) ((n) == 64 ? ~0ull : (1ull << (n)) - 1)
static inline int dma_set_mask(struct device *d, u64 m) { (void)d; (void)m; return 0; }
#define dma_set_coherent_mask dma_set_mask
#define dma_set_mask_and_coherent dma_set_mask
static inline void *dma_alloc_coherent(struct device *d, size_t n, dma_addr_t *a, gfp_t f) { (void)d; (void)f; return dma_get(n, a); } static inline void dma_free_coherent(struct device *d, size_t n, void *p, dma_addr_t a) { (void)d; (void)a; dma_put(p, n); }
static inline dma_addr_t dma_map_single(struct device *d, void *p, size_t n, int w) { (void)d; return dma_in(p, n, w == DMA_TO_DEVICE); } static inline void dma_unmap_single(struct device *d, dma_addr_t a, size_t n, int w) { (void)d; (void)w; dma_out(a, n); } static inline int dma_mapping_error(struct device *d, dma_addr_t a) { (void)d; return !a; }
#define dma_sync_single_for_cpu(d, a, n, w) dma_out(a, n)
#define dma_sync_single_for_device(d, a, n, w) __sync_synchronize()
static inline u8 readb(const volatile void *p) { return *(const volatile u8 *)p; } static inline u16 readw(const volatile void *p) { return *(const volatile u16 *)p; } u32 pretend_read(const volatile void *p); void pretend_write16(u16 v, volatile void *p); void host_look(int when, int cut); u32 host_lock(void); extern bool by_hand; void hand_rings(void); static inline u32 readl(const volatile void *p) { if (pretend) return pretend_read(p); return *(const volatile u32 *)p; } static inline void writeb(u8 v, volatile void *p) { *(volatile u8 *)p = v; } static inline void writew(u16 v, volatile void *p) { if (by_hand) hand_rings(); *(volatile u16 *)p = v; if (pretend) pretend_write16(v, p); } static inline void writel(u32 v, volatile void *p) { *(volatile u32 *)p = v; }
struct module; struct firmware { size_t size; const u8 *data; }; int request_firmware(const struct firmware **f, const char *name, struct device *d); void release_firmware(const struct firmware *f);
#define firmware_request_nowarn request_firmware
#define request_partial_firmware_into_buf(f, n, d, b, s, o) firmware_part(f, n, b, s, o)
int firmware_part(const struct firmware **f, const char *name, void *buf, size_t size, size_t off);
struct dmi_system_id { void *driver_data; const char *ident; struct { int slot; const char *substr; } matches[4]; };
#define DMI_MATCH(a, b) { (a), (b) }
enum { DMI_SYS_VENDOR = 1, DMI_PRODUCT_NAME, DMI_BOARD_NAME, DMI_PRODUCT_FAMILY, DMI_PRODUCT_SKU, DMI_BIOS_VENDOR, DMI_BOARD_VENDOR, DMI_PRODUCT_VERSION };
static inline const struct dmi_system_id *dmi_first_match(const struct dmi_system_id *t) { (void)t; return NULL; } static inline int dmi_check_system(const struct dmi_system_id *t) { (void)t; return 0; }
union acpi_object { int type; struct { int type; u64 value; } integer; struct { int type; u32 length; u8 *pointer; } buffer; };
#define ACPI_TYPE_INTEGER 1
#define ACPI_TYPE_BUFFER 3
#define ACPI_HANDLE(d) ((void)(d), NULL)
#define ACPI_FREE(p) free(p)
 static inline const char *dmi_get_system_info(int x) { (void)x; return NULL; } typedef void *acpi_handle; typedef struct { u8 b[16]; } guid_t;
#define GUID_INIT(a, b, c, ...) { { 0 } }
static inline union acpi_object *acpi_evaluate_dsm(acpi_handle h, const guid_t *g, u64 r, u64 f, union acpi_object *a) { (void)h; (void)g; (void)r; (void)f; (void)a; return NULL; }
static inline void dev_coredumpv(struct device *d, void *p, size_t n, gfp_t f) { (void)d; (void)n; (void)f; free(p); }
