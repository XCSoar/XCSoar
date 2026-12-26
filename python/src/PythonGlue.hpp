// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include <Python.h>

/**
 * Cast a function which accepts keyword arguments to the type
 * expected by PyMethodDef.  CPython casts it back according to the
 * METH_KEYWORDS flag before calling it.  The detour over void(*)()
 * is what avoids -Wcast-function-type.
 */
template<typename Self>
inline PyCFunction
ToPyCFunction(PyObject *(*f)(Self *, PyObject *, PyObject *)) noexcept
{
  return reinterpret_cast<PyCFunction>(reinterpret_cast<void (*)()>(f));
}

#if PY_MAJOR_VERSION >= 3
  PyMODINIT_FUNC PyInit_xcsoar();
#else
  PyMODINIT_FUNC initxcsoar();
#endif
