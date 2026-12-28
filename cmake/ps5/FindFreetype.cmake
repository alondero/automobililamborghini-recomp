if(NOT TARGET Freetype::Freetype)
    message(FATAL_ERROR "FreeType must be configured before RmlUi")
endif()
set(FREETYPE_FOUND TRUE)
