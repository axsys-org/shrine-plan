// Native adapter for a rooted PLAN session. enki-session.c is included by
// session.nix. Use CPython's stable ABI, with no Python package dependency.
#define Py_LIMITED_API 0x030a0000
#include <Python.h>
#include "plan/build.h"

// stdlib/json sum tags, in Foil constructor order. No JSON text is created.
enum { J_ARRAY, J_BOOLEAN, J_NULL, J_NUMBER, J_OBJECT, J_REAL, J_STRING };

// Keep every child rooted until the parent allocation succeeds. A collection
// can move both the inputs and the session while an argument is being built.
static void wrap(pl_thread *thread, pl_val tag, size_t mark) {
    uint32_t n = thread->vsp - mark;
    pl_val value = 0;
    if (n) {
        pl_gc_reserve(thread, PL_APP_CELLS(n));
        value = pl_mk_app_from(thread, tag, n, thread->vstack + mark);
    }
    thread->vsp = mark;
    pl_vpush(thread, value);
}

static bool push_text(pl_thread *thread, PyObject *text) {
    if (!PyUnicode_Check(text)) {
        PyErr_SetString(PyExc_TypeError, "Expected a text field or identifier");
        return false;
    }
    Py_ssize_t n;
    const char *s = PyUnicode_AsUTF8AndSize(text, &n);
    if (!s) return false;
    if (memchr(s, 0, n)) {
        PyErr_SetString(PyExc_ValueError, "NUL in a Foil text value");
        return false;
    }
    pl_vpush(thread, pl_nat_from_bytes(thread, (const uint8_t *)s, n));
    return true;
}

static bool push_value(pl_thread *thread, PyObject *value, unsigned depth) {
    size_t mark = thread->vsp;
    pl_val tag;
    if (depth > 64) {
        PyErr_SetString(PyExc_ValueError, "Workspace value nested too deeply");
        return false;
    }
    if (value == Py_None) {
        tag = J_NULL;
        pl_vpush(thread, 0);
    } else if (PyBool_Check(value)) {
        tag = J_BOOLEAN;
        pl_vpush(thread, value == Py_True);
    } else if (PyLong_Check(value)) {
        tag = J_NUMBER;
        long long i = PyLong_AsLongLong(value);
        if (PyErr_Occurred()) return false;
        uint64_t magnitude = i < 0 ? -(uint64_t)i : (uint64_t)i;
        pl_vpush(thread, i < 0);
        if (magnitude > PL_NAT63_MAX) {
            PyErr_SetString(PyExc_OverflowError, "Workspace integer out of range");
            return false;
        }
        pl_vpush(thread, magnitude);
    } else if (PyUnicode_Check(value)) {
        tag = J_STRING;
        if (!push_text(thread, value)) return false;
    } else if (PyList_Check(value)) {
        tag = J_ARRAY;
        for (Py_ssize_t i = 0; i < PyList_Size(value); ++i)
            if (!push_value(thread, PyList_GetItem(value, i), depth+1)) return false;
        wrap(thread, 0, mark);
    } else if (PyDict_Check(value)) {
        tag = J_OBJECT;
        Py_ssize_t pos = 0;
        PyObject *key, *item;
        while (PyDict_Next(value, &pos, &key, &item)) {
            size_t pair = thread->vsp;
            if (!push_text(thread, key) || !push_value(thread, item, depth+1)) return false;
            wrap(thread, 0, pair);
        }
        wrap(thread, 0, mark);
    } else {
        PyErr_SetString(PyExc_TypeError, "Unsupported workspace value");
        return false;
    }
    wrap(thread, tag, mark);
    return true;
}

static PyObject *invalid(void) {
    PyErr_SetString(PyExc_ValueError, "Invalid Foil workspace projection");
    return NULL;
}

static PyObject *text_value(pl_val value) {
    value = pl_resolve(value);
    if (!pl_is_nat(value)) return invalid();
    size_t n = pl_nat_byte_len(value);
    char *s = PyMem_Malloc(n);
    if (!s) return PyErr_NoMemory();
    for (size_t i = 0; i < n; ++i) s[i] = pl_nat_byte_at(value, i);
    PyObject *text = PyUnicode_DecodeUTF8(s, n, "strict");
    PyMem_Free(s);
    return text;
}

static PyObject *project(pl_val value, unsigned depth) {
    pl_cell *node = pl_as(PL_TAG_APP, pl_resolve(value));
    if (!node || depth > 64) return invalid();
    pl_val tag = pl_app_head(node);
    if (pl_app_n(node) != (tag == J_NUMBER ? 2 : 1)) return invalid();
    pl_val arg = pl_resolve(pl_app_args(node)[0]);
    if (tag == J_NULL) Py_RETURN_NONE;
    if (tag == J_BOOLEAN && arg <= 1) return PyBool_FromLong(arg);
    if (tag == J_STRING) return text_value(arg);
    if (tag == J_NUMBER && !arg) {
        pl_val n = pl_resolve(pl_app_args(node)[1]);
        return pl_is_nat63(n) ? PyLong_FromUnsignedLongLong(n) : invalid();
    }
    if (tag != J_ARRAY && tag != J_OBJECT) return invalid();
    pl_cell *row = pl_as(PL_TAG_APP, arg);
    if (arg && (!row || pl_app_head(row))) return invalid();
    PyObject *out = tag == J_OBJECT ? PyDict_New() : PyList_New(0);
    if (!out) return NULL;
    for (size_t i = 0; row && i < pl_app_n(row); ++i) {
        pl_val child = pl_resolve(pl_app_args(row)[i]);
        PyObject *key = NULL;
        if (tag == J_OBJECT) {
            pl_cell *pair = pl_as(PL_TAG_APP, child);
            if (!pair || pl_app_head(pair) || pl_app_n(pair) != 2) {
                Py_DECREF(out);
                return invalid();
            }
            key = text_value(pl_app_args(pair)[0]);
            if (!key) { Py_DECREF(out); return NULL; }
            child = pl_app_args(pair)[1];
        }
        PyObject *item = project(child, depth+1);
        int failed = !item || (key ? PyDict_SetItem(out,key,item) : PyList_Append(out,item));
        Py_XDECREF(key);
        Py_XDECREF(item);
        if (failed) { Py_DECREF(out); return NULL; }
    }
    return out;
}

// Even slots are committed roots. Odd slots are proposals, committed only
// after all participants in an operation have accepted their inputs.
PyObject *pin_step_value(PinSession *s, uint32_t slot, PyObject *op, PyObject *key, PyObject *args,
                         PyObject *doc, uint32_t x, uint32_t y, uint32_t z) {
    pl_thread *thread = s->thread;
    if (!thread || slot > 65535 || !PyTuple_Check(args) || PyTuple_Size(args) > 65535)
        return invalid();
    size_t at = slot * 2;
    while (thread->vsp <= at+1) pl_vpush(thread,0);
    size_t base = thread->vsp;
    thread->vstack[at+1] = thread->vstack[at];
    pl_vpush(thread,thread->vstack[at]);
    if (!push_text(thread, op) || !push_text(thread, key)) goto fail;
    size_t mark = thread->vsp;
    for (Py_ssize_t i = 0; i < PyTuple_Size(args); ++i)
        if (!push_text(thread, PyTuple_GetItem(args,i))) goto fail;
    wrap(thread, 0,mark);
    if (!push_value(thread, doc,0)) goto fail;
    pl_vpush(thread,x);
    pl_vpush(thread,y);
    pl_vpush(thread,z);
    if (pin_run(s, base)) {
        PyErr_SetString(PyExc_ValueError,s->error);
        return NULL;
    }
    pl_cell *pair = pl_as(PL_TAG_APP, pl_resolve(pl_thread_result(thread)));
    if (!pair || pl_app_head(pair) || pl_app_n(pair) != 2) return invalid();
    thread->vstack[at+1] = pl_resolve(pl_app_args(pair)[0]);
    return project(pl_app_args(pair)[1],0);
fail:
    thread->vsp = base;
    return NULL;
}

void pin_commit(PinSession *s, uint32_t slot) {
    pl_thread *thread = s->thread;
    size_t at = slot * 2;
    if (thread && at + 1 < thread->vsp)
        thread->vstack[at] = thread->vstack[at+1];
}

void pin_reset(PinSession *s, uint32_t slot) {
    pl_thread *thread = s->thread;
    size_t at = slot * 2;
    if (thread && at + 1 < thread->vsp)
        thread->vstack[at] = thread->vstack[at+1] = 0;
}
