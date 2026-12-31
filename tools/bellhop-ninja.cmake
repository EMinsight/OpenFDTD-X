# bellhopcuda の最上位は LANGUAGES NONE。子での検出だけでは、Ninja の
# msvc_deps_prefix に /showIncludes のローカライズされた接頭辞が渡らない。
if(NOT CMAKE_CXX_COMPILER_LOADED)
    enable_language(CXX)
endif()
