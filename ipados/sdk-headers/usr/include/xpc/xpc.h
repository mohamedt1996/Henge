/* Hand-written stand-in for libxpc's public header: the core object, dictionary, array and connection API
   (names and values as in Apple's public SDK). */
#ifndef __XPC_H__
#define __XPC_H__
#include <os/object.h>
#include <dispatch/dispatch.h>
#include <sys/mman.h>
#include <uuid/uuid.h>
#include <stdbool.h>
#include <stdint.h>
#include <unistd.h>
#include <fcntl.h>
#include <bsm/audit.h>
#include <mach/mach.h>
__BEGIN_DECLS
#define XPC_EXPORT extern __attribute__((visibility("default")))
#define XPC_NONNULL1 __attribute__((nonnull(1)))
#define XPC_WARN_RESULT __attribute__((warn_unused_result))
#define XPC_RETURNS_RETAINED OS_OBJECT_RETURNS_RETAINED
#define XPC_API_VERSION 20200610

#if OS_OBJECT_USE_OBJC
OS_OBJECT_DECL(xpc_object);
#define XPC_DECL(name) typedef xpc_object_t name##_t
#define XPC_GLOBAL_OBJECT(object) ((OS_OBJECT_BRIDGE xpc_object_t)&(object))
#else
typedef void * xpc_object_t;
#define XPC_DECL(name) typedef struct _##name##_s * name##_t
#define XPC_GLOBAL_OBJECT(object) (&(object))
#endif
typedef const struct _xpc_type_s * xpc_type_t;
XPC_DECL(xpc_connection);
XPC_DECL(xpc_endpoint);
XPC_DECL(xpc_activity);
typedef void (^xpc_handler_t)(xpc_object_t object);
typedef bool (^xpc_dictionary_applier_t)(const char *key, xpc_object_t value);
typedef bool (^xpc_array_applier_t)(size_t index, xpc_object_t value);
typedef void (*xpc_finalizer_t)(void *value);

#define XPC_TYPE_CONNECTION (&_xpc_type_connection)
#define XPC_TYPE_ENDPOINT (&_xpc_type_endpoint)
#define XPC_TYPE_NULL (&_xpc_type_null)
#define XPC_TYPE_BOOL (&_xpc_type_bool)
#define XPC_TYPE_INT64 (&_xpc_type_int64)
#define XPC_TYPE_UINT64 (&_xpc_type_uint64)
#define XPC_TYPE_DOUBLE (&_xpc_type_double)
#define XPC_TYPE_DATE (&_xpc_type_date)
#define XPC_TYPE_DATA (&_xpc_type_data)
#define XPC_TYPE_STRING (&_xpc_type_string)
#define XPC_TYPE_UUID (&_xpc_type_uuid)
#define XPC_TYPE_FD (&_xpc_type_fd)
#define XPC_TYPE_SHMEM (&_xpc_type_shmem)
#define XPC_TYPE_ARRAY (&_xpc_type_array)
#define XPC_TYPE_DICTIONARY (&_xpc_type_dictionary)
#define XPC_TYPE_ERROR (&_xpc_type_error)
#define XPC_TYPE_ACTIVITY (&_xpc_type_activity)
XPC_EXPORT const struct _xpc_type_s _xpc_type_connection, _xpc_type_endpoint, _xpc_type_null, _xpc_type_bool,
    _xpc_type_int64, _xpc_type_uint64, _xpc_type_double, _xpc_type_date, _xpc_type_data, _xpc_type_string,
    _xpc_type_uuid, _xpc_type_fd, _xpc_type_shmem, _xpc_type_array, _xpc_type_dictionary, _xpc_type_error,
    _xpc_type_activity;

XPC_EXPORT const struct _xpc_bool_s _xpc_bool_true, _xpc_bool_false;
#define XPC_BOOL_TRUE XPC_GLOBAL_OBJECT(_xpc_bool_true)
#define XPC_BOOL_FALSE XPC_GLOBAL_OBJECT(_xpc_bool_false)
XPC_EXPORT const struct _xpc_dictionary_s _xpc_error_connection_interrupted, _xpc_error_connection_invalid,
    _xpc_error_termination_imminent;
#define XPC_ERROR_CONNECTION_INTERRUPTED XPC_GLOBAL_OBJECT(_xpc_error_connection_interrupted)
#define XPC_ERROR_CONNECTION_INVALID XPC_GLOBAL_OBJECT(_xpc_error_connection_invalid)
#define XPC_ERROR_TERMINATION_IMMINENT XPC_GLOBAL_OBJECT(_xpc_error_termination_imminent)
XPC_EXPORT const char * const _xpc_error_key_description;
#define XPC_ERROR_KEY_DESCRIPTION _xpc_error_key_description
XPC_EXPORT const char * const _xpc_event_key_name;
#define XPC_EVENT_KEY_NAME _xpc_event_key_name
#define XPC_ARRAY_APPEND ((size_t)(-1))
#define XPC_CONNECTION_MACH_SERVICE_LISTENER (1 << 0)
#define XPC_CONNECTION_MACH_SERVICE_PRIVILEGED (1 << 1)

XPC_EXPORT xpc_type_t xpc_get_type(xpc_object_t object);
XPC_EXPORT const char *xpc_type_get_name(xpc_type_t type);
XPC_EXPORT xpc_object_t xpc_retain(xpc_object_t object);
XPC_EXPORT void xpc_release(xpc_object_t object);
XPC_EXPORT XPC_RETURNS_RETAINED xpc_object_t xpc_copy(xpc_object_t object);
XPC_EXPORT bool xpc_equal(xpc_object_t object1, xpc_object_t object2);
XPC_EXPORT size_t xpc_hash(xpc_object_t object);
XPC_EXPORT char *xpc_copy_description(xpc_object_t object);

XPC_EXPORT XPC_RETURNS_RETAINED xpc_object_t xpc_null_create(void);
XPC_EXPORT XPC_RETURNS_RETAINED xpc_object_t xpc_bool_create(bool value);
XPC_EXPORT bool xpc_bool_get_value(xpc_object_t xbool);
XPC_EXPORT XPC_RETURNS_RETAINED xpc_object_t xpc_int64_create(int64_t value);
XPC_EXPORT int64_t xpc_int64_get_value(xpc_object_t xint);
XPC_EXPORT XPC_RETURNS_RETAINED xpc_object_t xpc_uint64_create(uint64_t value);
XPC_EXPORT uint64_t xpc_uint64_get_value(xpc_object_t xuint);
XPC_EXPORT XPC_RETURNS_RETAINED xpc_object_t xpc_double_create(double value);
XPC_EXPORT double xpc_double_get_value(xpc_object_t xdouble);
XPC_EXPORT XPC_RETURNS_RETAINED xpc_object_t xpc_date_create(int64_t interval);
XPC_EXPORT XPC_RETURNS_RETAINED xpc_object_t xpc_date_create_from_current(void);
XPC_EXPORT int64_t xpc_date_get_value(xpc_object_t xdate);
XPC_EXPORT XPC_RETURNS_RETAINED xpc_object_t xpc_data_create(const void *bytes, size_t length);
XPC_EXPORT XPC_RETURNS_RETAINED xpc_object_t xpc_data_create_with_dispatch_data(dispatch_data_t ddata);
XPC_EXPORT size_t xpc_data_get_length(xpc_object_t xdata);
XPC_EXPORT const void *xpc_data_get_bytes_ptr(xpc_object_t xdata);
XPC_EXPORT size_t xpc_data_get_bytes(xpc_object_t xdata, void *buffer, size_t off, size_t length);
XPC_EXPORT XPC_RETURNS_RETAINED xpc_object_t xpc_string_create(const char *string);
XPC_EXPORT XPC_RETURNS_RETAINED xpc_object_t xpc_string_create_with_format(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
XPC_EXPORT size_t xpc_string_get_length(xpc_object_t xstring);
XPC_EXPORT const char *xpc_string_get_string_ptr(xpc_object_t xstring);
XPC_EXPORT XPC_RETURNS_RETAINED xpc_object_t xpc_uuid_create(const uuid_t uuid);
XPC_EXPORT const uint8_t *xpc_uuid_get_bytes(xpc_object_t xuuid);
XPC_EXPORT XPC_RETURNS_RETAINED xpc_object_t xpc_fd_create(int fd);
XPC_EXPORT int xpc_fd_dup(xpc_object_t xfd);
XPC_EXPORT XPC_RETURNS_RETAINED xpc_object_t xpc_shmem_create(void *region, size_t length);
XPC_EXPORT size_t xpc_shmem_map(xpc_object_t xshmem, void **region);

XPC_EXPORT XPC_RETURNS_RETAINED xpc_object_t xpc_array_create(xpc_object_t const *objects, size_t count);
XPC_EXPORT XPC_RETURNS_RETAINED xpc_object_t xpc_array_create_empty(void);
XPC_EXPORT void xpc_array_set_value(xpc_object_t xarray, size_t index, xpc_object_t value);
XPC_EXPORT void xpc_array_append_value(xpc_object_t xarray, xpc_object_t value);
XPC_EXPORT size_t xpc_array_get_count(xpc_object_t xarray);
XPC_EXPORT xpc_object_t xpc_array_get_value(xpc_object_t xarray, size_t index);
XPC_EXPORT bool xpc_array_apply(xpc_object_t xarray, xpc_array_applier_t applier);
XPC_EXPORT void xpc_array_set_string(xpc_object_t xarray, size_t index, const char *string);
XPC_EXPORT void xpc_array_set_int64(xpc_object_t xarray, size_t index, int64_t value);
XPC_EXPORT void xpc_array_set_bool(xpc_object_t xarray, size_t index, bool value);
XPC_EXPORT const char *xpc_array_get_string(xpc_object_t xarray, size_t index);
XPC_EXPORT int64_t xpc_array_get_int64(xpc_object_t xarray, size_t index);
XPC_EXPORT bool xpc_array_get_bool(xpc_object_t xarray, size_t index);
XPC_EXPORT xpc_object_t xpc_array_get_dictionary(xpc_object_t xarray, size_t index);

XPC_EXPORT XPC_RETURNS_RETAINED xpc_object_t xpc_dictionary_create(const char * const *keys, xpc_object_t const *values, size_t count);
XPC_EXPORT XPC_RETURNS_RETAINED xpc_object_t xpc_dictionary_create_empty(void);
XPC_EXPORT XPC_RETURNS_RETAINED xpc_object_t xpc_dictionary_create_reply(xpc_object_t original);
XPC_EXPORT void xpc_dictionary_set_value(xpc_object_t xdict, const char *key, xpc_object_t value);
XPC_EXPORT xpc_object_t xpc_dictionary_get_value(xpc_object_t xdict, const char *key);
XPC_EXPORT size_t xpc_dictionary_get_count(xpc_object_t xdict);
XPC_EXPORT bool xpc_dictionary_apply(xpc_object_t xdict, xpc_dictionary_applier_t applier);
XPC_EXPORT xpc_connection_t xpc_dictionary_get_remote_connection(xpc_object_t xdict);
XPC_EXPORT void xpc_dictionary_set_bool(xpc_object_t xdict, const char *key, bool value);
XPC_EXPORT void xpc_dictionary_set_int64(xpc_object_t xdict, const char *key, int64_t value);
XPC_EXPORT void xpc_dictionary_set_uint64(xpc_object_t xdict, const char *key, uint64_t value);
XPC_EXPORT void xpc_dictionary_set_double(xpc_object_t xdict, const char *key, double value);
XPC_EXPORT void xpc_dictionary_set_data(xpc_object_t xdict, const char *key, const void *bytes, size_t length);
XPC_EXPORT void xpc_dictionary_set_string(xpc_object_t xdict, const char *key, const char *string);
XPC_EXPORT void xpc_dictionary_set_uuid(xpc_object_t xdict, const char *key, const uuid_t uuid);
XPC_EXPORT void xpc_dictionary_set_fd(xpc_object_t xdict, const char *key, int fd);
XPC_EXPORT void xpc_dictionary_set_mach_send(xpc_object_t xdict, const char *key, mach_port_t port);
XPC_EXPORT bool xpc_dictionary_get_bool(xpc_object_t xdict, const char *key);
XPC_EXPORT int64_t xpc_dictionary_get_int64(xpc_object_t xdict, const char *key);
XPC_EXPORT uint64_t xpc_dictionary_get_uint64(xpc_object_t xdict, const char *key);
XPC_EXPORT double xpc_dictionary_get_double(xpc_object_t xdict, const char *key);
XPC_EXPORT const void *xpc_dictionary_get_data(xpc_object_t xdict, const char *key, size_t *length);
XPC_EXPORT const char *xpc_dictionary_get_string(xpc_object_t xdict, const char *key);
XPC_EXPORT const uint8_t *xpc_dictionary_get_uuid(xpc_object_t xdict, const char *key);
XPC_EXPORT int xpc_dictionary_dup_fd(xpc_object_t xdict, const char *key);
XPC_EXPORT xpc_object_t xpc_dictionary_get_dictionary(xpc_object_t xdict, const char *key);
XPC_EXPORT xpc_object_t xpc_dictionary_get_array(xpc_object_t xdict, const char *key);

XPC_EXPORT XPC_RETURNS_RETAINED xpc_connection_t xpc_connection_create(const char *name, dispatch_queue_t targetq);
XPC_EXPORT XPC_RETURNS_RETAINED xpc_connection_t xpc_connection_create_mach_service(const char *name, dispatch_queue_t targetq, uint64_t flags);
XPC_EXPORT XPC_RETURNS_RETAINED xpc_connection_t xpc_connection_create_from_endpoint(xpc_endpoint_t endpoint);
XPC_EXPORT XPC_RETURNS_RETAINED xpc_endpoint_t xpc_endpoint_create(xpc_connection_t connection);
XPC_EXPORT void xpc_connection_set_target_queue(xpc_connection_t connection, dispatch_queue_t targetq);
XPC_EXPORT void xpc_connection_set_event_handler(xpc_connection_t connection, xpc_handler_t handler);
XPC_EXPORT void xpc_connection_activate(xpc_connection_t connection);
XPC_EXPORT void xpc_connection_suspend(xpc_connection_t connection);
XPC_EXPORT void xpc_connection_resume(xpc_connection_t connection);
XPC_EXPORT void xpc_connection_cancel(xpc_connection_t connection);
XPC_EXPORT void xpc_connection_send_message(xpc_connection_t connection, xpc_object_t message);
XPC_EXPORT void xpc_connection_send_barrier(xpc_connection_t connection, dispatch_block_t barrier);
XPC_EXPORT void xpc_connection_send_message_with_reply(xpc_connection_t connection, xpc_object_t message,
                                                       dispatch_queue_t replyq, xpc_handler_t handler);
XPC_EXPORT XPC_RETURNS_RETAINED xpc_object_t xpc_connection_send_message_with_reply_sync(xpc_connection_t connection, xpc_object_t message);
XPC_EXPORT const char *xpc_connection_get_name(xpc_connection_t connection);
XPC_EXPORT uid_t xpc_connection_get_euid(xpc_connection_t connection);
XPC_EXPORT gid_t xpc_connection_get_egid(xpc_connection_t connection);
XPC_EXPORT pid_t xpc_connection_get_pid(xpc_connection_t connection);
XPC_EXPORT au_asid_t xpc_connection_get_asid(xpc_connection_t connection);
XPC_EXPORT void xpc_connection_set_context(xpc_connection_t connection, void *context);
XPC_EXPORT void *xpc_connection_get_context(xpc_connection_t connection);
XPC_EXPORT void xpc_connection_set_finalizer_f(xpc_connection_t connection, xpc_finalizer_t finalizer);
XPC_EXPORT int xpc_connection_set_peer_code_signing_requirement(xpc_connection_t connection, const char *requirement);
typedef void (*xpc_connection_handler_t)(xpc_connection_t connection);
XPC_EXPORT void xpc_main(xpc_connection_handler_t handler) __attribute__((noreturn));
XPC_EXPORT void xpc_transaction_begin(void);
XPC_EXPORT void xpc_transaction_end(void);
XPC_EXPORT void xpc_set_event_stream_handler(const char *stream, dispatch_queue_t targetq, xpc_handler_t handler);
__END_DECLS
#endif
