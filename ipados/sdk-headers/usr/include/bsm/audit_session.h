/* Hand-written stand-in for <bsm/audit_session.h>: audit session flags and the session port API
   (values as in Apple's public SDK). */
#ifndef _BSM_AUDIT_SESSION_H_
#define _BSM_AUDIT_SESSION_H_
#include <bsm/audit.h>
#include <mach/mach_types.h>
#define AU_SESSION_FLAG_IS_INITIAL          0x0001
#define AU_SESSION_FLAG_HAS_GRAPHIC_ACCESS  0x0010
#define AU_SESSION_FLAG_HAS_TTY             0x0020
#define AU_SESSION_FLAG_IS_REMOTE           0x1000
#define AU_SESSION_FLAG_HAS_CONSOLE_ACCESS  0x2000
#define AU_SESSION_FLAG_HAS_AUTHENTICATED   0x4000
__BEGIN_DECLS
mach_port_name_t audit_session_self(void);
au_asid_t audit_session_join(mach_port_name_t port);
int audit_session_port(au_asid_t asid, mach_port_name_t *portname);
__END_DECLS
#endif
