/* Faux noyau minimal pour exécuter la LOGIQUE des pilotes sur un PC.
 * Aucune propriété temps réel n'est simulée : le temps est virtuel. */
#ifndef SIM_H
#define SIM_H
#include <assert.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>
#include <linux/types.h>

typedef uint32_t u32;
typedef long long nanosecs_rel_t;
typedef unsigned long long nanosecs_abs_t;
#define __user
#define __iomem
#define __init
#define __exit
#define module_param(a, b, c) static const void *sim_param_##a __attribute__((unused)) = &a;
#define MODULE_PARM_DESC(a, b)
#define MODULE_LICENSE(a)
#define MODULE_AUTHOR(a)
#define MODULE_DESCRIPTION(a)
#define module_init(f) static int (*sim_module_init)(void) = f;
#define module_exit(f) static void (*sim_module_exit)(void) = f;

/* --- temps virtuel et registres GPIO --- */
static nanosecs_abs_t sim_now = 1000000000ULL;
static uint32_t sim_reg[64];
static void (*sim_on_write)(unsigned int off, uint32_t v);
static inline uint32_t readl(const void *a) { return *(const uint32_t *)a; }
static inline void writel(uint32_t v, void *a)
{
	unsigned int off = (unsigned int)((char *)a - (char *)sim_reg);

	sim_reg[off / 4] = v;
	if (sim_on_write)
		sim_on_write(off, v);
}
#define ioremap(base, size) ((void *)sim_reg)
#define iounmap(p) ((void)(p))
static inline int gpio_request(unsigned g, const char *n) { return 0; }
static inline void gpio_free(unsigned g) { }
static inline int gpio_direction_input(unsigned g) { return 0; }
static inline int gpio_direction_output(unsigned g, int v) { return 0; }
static inline int gpio_to_irq(unsigned g) { return 100 + g; }
#define IRQ_TYPE_EDGE_BOTH 3
static inline int irq_set_irq_type(int irq, int t) { return 0; }

/* --- RTDM --- */
struct rtdm_fd { int unused; };
typedef struct { int x; } rtdm_lock_t, rtdm_mutex_t, rtdm_task_t;
typedef int rtdm_lockctx_t;
typedef struct { int pending; } rtdm_event_t;
typedef struct rtdm_irq { int (*handler)(struct rtdm_irq *); } rtdm_irq_t;
#define RTDM_IRQ_HANDLED 1
#define RTDM_CLASS_EXPERIMENTAL 224
#define RTDM_NAMED_DEVICE 1
#define RTDM_EXCLUSIVE 2
#define RTDM_PROFILE_INFO(n, c, s, v) { c }
struct rtdm_driver {
	struct { int c; } profile_info;
	int device_flags, device_count;
	struct {
		int (*open)(struct rtdm_fd *, int);
		void (*close)(struct rtdm_fd *);
		ssize_t (*read_rt)(struct rtdm_fd *, void *, size_t);
		ssize_t (*write_rt)(struct rtdm_fd *, const void *, size_t);
	} ops;
};
struct rtdm_device { struct rtdm_driver *driver; const char *label; };

static inline int rtdm_dev_register(struct rtdm_device *d) { return 0; }
static inline void rtdm_dev_unregister(struct rtdm_device *d) { }
static inline void rtdm_lock_init(rtdm_lock_t *l) { }
static inline void rtdm_lock_get(rtdm_lock_t *l) { }
static inline void rtdm_lock_put(rtdm_lock_t *l) { }
#define rtdm_lock_get_irqsave(l, c) ((c) = 0, (void)(l))
#define rtdm_lock_put_irqrestore(l, c) ((void)(l), (void)(c))
static inline void rtdm_mutex_init(rtdm_mutex_t *m) { }
static inline void rtdm_mutex_destroy(rtdm_mutex_t *m) { }
static inline int rtdm_mutex_lock(rtdm_mutex_t *m) { return 0; }
static inline int rtdm_mutex_unlock(rtdm_mutex_t *m) { return 0; }
static inline void rtdm_event_init(rtdm_event_t *e, int p) { e->pending = p; }
static inline void rtdm_event_destroy(rtdm_event_t *e) { }
static inline void rtdm_event_signal(rtdm_event_t *e) { e->pending = 1; }
static inline void rtdm_event_clear(rtdm_event_t *e) { e->pending = 0; }
static int rtdm_event_timedwait(rtdm_event_t *e, nanosecs_rel_t t, void *seq);	/* fourni par le test */
static inline nanosecs_abs_t rtdm_clock_read_monotonic(void) { return sim_now; }
static inline void rtdm_task_busy_sleep(nanosecs_rel_t d) { sim_now += d; }
static inline int rtdm_task_sleep(nanosecs_rel_t d) { sim_now += d; return 0; }
#define rtdm_udiv64(n, d) ((n) / (d))
static inline int rtdm_irq_request(rtdm_irq_t *i, int no, int (*h)(rtdm_irq_t *),
				   int f, const char *n, void *a) { i->handler = h; return 0; }
static inline void rtdm_irq_free(rtdm_irq_t *i) { }
static void (*sim_task_proc)(void *);
static int sim_stop;
static inline int rtdm_task_init(rtdm_task_t *t, const char *n, void (*p)(void *),
				 void *a, int prio, nanosecs_rel_t per) { sim_task_proc = p; return 0; }
static inline void rtdm_task_destroy(rtdm_task_t *t) { sim_stop = 1; }
static inline int rtdm_task_should_stop(void) { return sim_stop; }
static inline int rtdm_safe_copy_to_user(struct rtdm_fd *f, void *d, const void *s, size_t n) { memcpy(d, s, n); return 0; }
static inline int rtdm_safe_copy_from_user(struct rtdm_fd *f, void *d, const void *s, size_t n) { memcpy(d, s, n); return 0; }
#endif
