#pragma once
#if defined(_MSC_VER)
    #if defined(EXPORT)
        #define EXPORT_API __declspec(dllexport)
    #else
        #define EXPORT_API __declspec(dllimport)
    #endif
#else
    #error "Not surpported"
#endif
