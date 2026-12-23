# Vendored external native libraries, built directly without AGP Prefab / Maven artifacts.

add_library(cxx STATIC
        cxx/src/algorithm.cpp
        cxx/src/any.cpp
        cxx/src/atomic.cpp
        cxx/src/barrier.cpp
        cxx/src/bind.cpp
        cxx/src/charconv.cpp
        cxx/src/chrono.cpp
        cxx/src/condition_variable.cpp
        cxx/src/condition_variable_destructor.cpp
        cxx/src/debug.cpp
        cxx/src/exception.cpp
        cxx/src/filesystem/directory_iterator.cpp
        cxx/src/filesystem/int128_builtins.cpp
        cxx/src/filesystem/operations.cpp
        cxx/src/functional.cpp
        cxx/src/future.cpp
        cxx/src/hash.cpp
        cxx/src/ios.cpp
        cxx/src/iostream.cpp
        cxx/src/locale.cpp
        cxx/src/memory.cpp
        cxx/src/mutex.cpp
        cxx/src/mutex_destructor.cpp
        cxx/src/new.cpp
        cxx/src/optional.cpp
        cxx/src/random.cpp
        cxx/src/regex.cpp
        cxx/src/shared_mutex.cpp
        cxx/src/stdexcept.cpp
        cxx/src/string.cpp
        cxx/src/strstream.cpp
        cxx/src/system_error.cpp
        cxx/src/thread.cpp
        cxx/src/typeinfo.cpp
        cxx/src/utility.cpp
        cxx/src/valarray.cpp
        cxx/src/variant.cpp
        cxx/src/vector.cpp
        cxx/src/abi/abort_message.cpp
        cxx/src/abi/cxa_aux_runtime.cpp
        cxx/src/abi/cxa_default_handlers.cpp
        cxx/src/abi/cxa_exception_storage.cpp
        cxx/src/abi/cxa_guard.cpp
        cxx/src/abi/cxa_handlers.cpp
        cxx/src/abi/cxa_noexception.cpp
        cxx/src/abi/cxa_thread_atexit.cpp
        cxx/src/abi/cxa_unexpected.cpp
        cxx/src/abi/cxa_vector.cpp
        cxx/src/abi/cxa_virtual.cpp
        cxx/src/abi/stdlib_exception.cpp
        cxx/src/abi/stdlib_new_delete.cpp
        cxx/src/abi/stdlib_stdexcept.cpp
        cxx/src/abi/stdlib_typeinfo.cpp
)
set_target_properties(cxx PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(cxx
        PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/cxx/include
        PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/cxx/include/abi)
target_compile_options(cxx PRIVATE
        -std=c++17
        -fno-exceptions
        -fno-rtti
        -fno-threadsafe-statics
        -fvisibility-global-new-delete-hidden
        -fvisibility=hidden
        -fvisibility-inlines-hidden
        -ffunction-sections
        -fdata-sections
        -Wno-macro-redefined
        -Wno-unknown-attributes)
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
