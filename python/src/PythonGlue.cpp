// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include <Python.h>
#include <datetime.h>

#include "PythonGlue.hpp"
#include "Flight.hpp"
#include "Airspaces.hpp"
#include "Util.hpp"


PyMethodDef xcsoar_methods[] = {
  {"encode", ToPyCFunction(xcsoar_encode), METH_VARARGS | METH_KEYWORDS, "Encode a list of numbers."},
  {nullptr, nullptr, 0, nullptr}
};

static struct PyModuleDef xcsoar_module = {
  PyModuleDef_HEAD_INIT,
  "xcsoar",       /* m_name */
  "XCSoar Tools", /* m_doc */
  -1,             /* m_size */
  xcsoar_methods, /* m_methods */
};

PyMODINIT_FUNC
PyInit_xcsoar()
{
  PyObject *m = PyModule_Create(&xcsoar_module);
  if (m == nullptr)
    return nullptr;

  PyDateTime_IMPORT;

  if (!Flight_init(m))
    return nullptr;

  if (!Airspaces_init(m))
    return nullptr;

  return m;
}
