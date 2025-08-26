#if defined(_MSC_VER)
    #if defined(EXPORT_CLASS)
        #define EXPORT_CLASS_API __declspec(dllexport)
    #else
        #define EXPORT_CLASS_API __declspec(dllimport)
    #endif
#else
    #error "Not surpported"
#endif