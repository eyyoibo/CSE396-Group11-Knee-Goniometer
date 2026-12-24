/**
 * @file mingw_msmf_compat.h
 * @brief Lets OpenCV's Media Foundation backend compile with MinGW-w64.
 *
 * Included by the compiler before cap_msmf.cpp (see CMakeLists.txt), which is
 * downloaded and not part of this repository.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

#ifndef KG_MINGW_MSMF_COMPAT_H
#define KG_MINGW_MSMF_COMPAT_H

#include <windows.h>

#include <comdef.h>
#include <mfapi.h>
#include <mfidl.h>

/* MinGW's macro defines a helper function, which does not work inside a class. */
#undef _COM_SMARTPTR_TYPEDEF
template <typename T>
struct kg_com_iid {
    static const IID &get() { return __uuidof(T); }
};
#define _COM_SMARTPTR_TYPEDEF(Interface, aIID) \
    typedef _com_ptr_t<_com_IIID_getter<Interface, &kg_com_iid<Interface>::get>> Interface##Ptr

/* Part of libmfplat.a but missing in the header. */
extern "C" HRESULT WINAPI MFCreateMFByteStreamOnStream(IStream *stream, IMFByteStream **out);

#endif /* KG_MINGW_MSMF_COMPAT_H */
