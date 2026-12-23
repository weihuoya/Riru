# Vendored external native libraries, built directly without AGP Prefab / Maven artifacts.

add_library(cxx STATIC
        src/algorithm.cpp
        src/any.cpp
        src/atomic.cpp
        src/barrier.cpp
        src/bind.cpp
        src/charconv.cpp
        src/chrono.cpp
        src/condition_variable.cpp
        src/condition_variable_destructor.cpp
        src/debug.cpp
        src/exception.cpp
        src/filesystem/directory_iterator.cpp
        src/filesystem/int128_builtins.cpp
        src/filesystem/operations.cpp
        src/functional.cpp
        src/future.cpp
        src/hash.cpp
        src/ios.cpp
        src/iostream.cpp
        src/locale.cpp
        src/memory.cpp
        src/mutex.cpp
        src/mutex_destructor.cpp
        src/new.cpp
        src/optional.cpp
        src/random.cpp
        src/regex.cpp
        src/shared_mutex.cpp
        src/stdexcept.cpp
        src/string.cpp
        src/strstream.cpp
        src/system_error.cpp
        src/thread.cpp
        src/typeinfo.cpp
        src/utility.cpp
        src/valarray.cpp
        src/variant.cpp
        src/vector.cpp
        src/abi/abort_message.cpp
        src/abi/cxa_aux_runtime.cpp
        src/abi/cxa_default_handlers.cpp
        src/abi/cxa_exception_storage.cpp
        src/abi/cxa_guard.cpp
        src/abi/cxa_handlers.cpp
        src/abi/cxa_noexception.cpp
        src/abi/cxa_thread_atexit.cpp
        src/abi/cxa_unexpected.cpp
        src/abi/cxa_vector.cpp
        src/abi/cxa_virtual.cpp
        src/abi/stdlib_exception.cpp
        src/abi/stdlib_new_delete.cpp
        src/abi/stdlib_stdexcept.cpp
        src/abi/stdlib_typeinfo.cpp
)
set_target_properties(cxx PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(cxx
        PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/cxx/include
        PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/cxx/include/abi)
target_compile_options(cxx PRIVATE
        -std=c++17
        -fvisibility-global-new-delete-hidden
        -fvisibility=hidden
        -fvisibility-inlines-hidden
        -ffunction-sections
        -fdata-sections
        -Wno-macro-redefined
        -Wno-unknown-attributes
        -D__ANDROID_API__=1)
target_compile_definitions(cxx PRIVATE
        LIBCXX_BUILDING_LIBCXXABI
        _LIBCPP_NO_EXCEPTIONS
        _LIBCPP_NO_RTTI
        _LIBCPP_BUILDING_LIBRARY
        _LIBCPP_DISABLE_VISIBILITY_ANNOTATIONS
        __STDC_FORMAT_MACROS
        _LIBCXXABI_NO_EXCEPTIONS
        HAS_THREAD_LOCAL)
add_library(cxx::cxx ALIAS cxx)

add_library(xhook STATIC
        xhook/xhook.c
        xhook/xh_core.c
        xhook/xh_elf.c
        xhook/xh_log.c
        xhook/xh_util.c
        xhook/xh_version.c)
set_target_properties(xhook PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(xhook PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/xhook/include)
target_compile_options(xhook PRIVATE
        -fvisibility=hidden
        -Wno-builtin-macro-redefined
        -D__FILE__=__FILE_NAME__)
target_link_libraries(xhook PRIVATE log dl)
add_library(xhook::xhook ALIAS xhook)

add_library(proc-maps-parser STATIC proc-maps-parser/pmparser.c)
set_target_properties(proc-maps-parser PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(proc-maps-parser PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/proc-maps-parser/include)
target_compile_options(proc-maps-parser PRIVATE
        -fvisibility=hidden
        -Wno-builtin-macro-redefined
        -D__FILE__=__FILE_NAME__)
target_link_libraries(proc-maps-parser PRIVATE log)
add_library(proc-maps-parser::proc-maps-parser ALIAS proc-maps-parser)
