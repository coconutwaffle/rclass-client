#pragma once

#if defined(_MSC_VER)
    #if defined(BUILD_STATIC_LIB)
        #define EXPORT_API
    #elif defined(EXPORT)
        #define EXPORT_API __declspec(dllexport)
    #else
        #define EXPORT_API __declspec(dllimport)
    #endif
#else
    #error "Only MSVC supported"
#endif
