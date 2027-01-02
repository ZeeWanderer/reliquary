set(core_sources catalog.cpp positions.cpp publication.cpp intake.cpp collections.cpp artwork.cpp
    librarian.cpp curation.cpp coverimage.cpp booksources.cpp epub.cpp)
add_library(library_core STATIC ${core_sources})
target_sources(library_core PUBLIC FILE_SET CXX_MODULES FILES
    catalog.cppm coverimage.cppm booksources.cppm epub.cppm
    PRIVATE FILE_SET internals TYPE CXX_MODULES FILES schema_p.cppm storage_p.cppm)
target_include_directories(library_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(library_core PUBLIC reliquary_sqlite libzip::zip PRIVATE reliquary_mcp)
qt_add_resources(library_core schema PREFIX "/" FILES catalog.sql catalog-v2.sql catalog-v3.sql)
qt_add_resources(library_core guidance PREFIX "/librarian"
    BASE "../resources/librarian" FILES ../resources/librarian/defaults.json)

# Desktop clients link the backends directly. Keep graphics and TLS out of
# idle stdio sessions and ordinary catalog calls, including EPUB inspection.
# Reuse the same PIC objects for the desktop and optional MCP modules.
function(library_backend backend source dependency)
    add_library(library_${backend} OBJECT ${source})
    set_target_properties(library_${backend} PROPERTIES POSITION_INDEPENDENT_CODE ON AUTOMOC OFF AUTOUIC OFF)
    target_link_libraries(library_${backend} PUBLIC ${dependency})
    add_library(library-${backend} MODULE)
    target_link_libraries(library-${backend} PRIVATE library_${backend})
    set_target_properties(library-${backend} PROPERTIES PREFIX "" AUTOMOC OFF AUTOUIC OFF)
endfunction()
library_backend(cover covercodec.cpp Qt6::Gui)
library_backend(http providerhttp.cpp Qt6::Network)
add_library(library_media STATIC)
target_link_libraries(library_media PUBLIC library_cover library_http)

add_library(library_mcp_media STATIC mcpmedia.cpp)
target_link_libraries(library_mcp_media PRIVATE reliquary_mcp)
target_compile_definitions(library_mcp_media PRIVATE
    LIBRARY_COVER_CODEC="$<TARGET_FILE_NAME:library-cover>"
    LIBRARY_PROVIDER_HTTP="$<TARGET_FILE_NAME:library-http>")
add_dependencies(library_mcp_media library-cover library-http)

add_executable(library-mcp mcp.cpp)
set_target_properties(library_core library_media library_mcp_media library-mcp
    PROPERTIES AUTOMOC OFF AUTOUIC OFF)
target_link_libraries(library-mcp PRIVATE library_core library_mcp_media reliquary_mcp)

add_library(library_shelf OBJECT shelf.cpp shelf.h shelfimages.cpp desktopinstance.cpp desktopinstance.h
    readerlaunch.cpp readerlaunch.h covers.cpp booklookup.cpp booklookup.h)
target_sources(library_shelf PUBLIC FILE_SET CXX_MODULES FILES covers.cppm shelfimages.cppm)
qt_add_qml_module(library_reader STATIC
    URI Library.Reader
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/Library/Reader"
    SOURCES reader.cpp reader.h readersurface.cpp readersurface.h
            readertext.cpp readerwire.h)
add_library(library_layout STATIC readerindex.cpp readerprocess.cpp readerrenderer.cpp resume.cpp readerwire.h)
target_sources(library_layout PUBLIC FILE_SET CXX_MODULES FILES rendering.cppm)
target_link_libraries(library_layout PUBLIC library_core Qt6::Gui)
target_link_libraries(library_reader PUBLIC library_layout)
add_executable(library-position positionmain.cpp)
target_link_libraries(library-position PRIVATE library_layout library_mcp_media)
set_target_properties(library-position library_layout PROPERTIES CXX_SCAN_FOR_MODULES ON AUTOMOC OFF AUTOUIC OFF)
add_dependencies(library-mcp library-position)
target_compile_definitions(library_core PRIVATE LIBRARY_POSITION_WORKER="$<TARGET_FILE_NAME:library-position>")
# Scan native importers and the Qt units that include their headers.
# Target-wide scanning would include resource and cache sources too.
set_source_files_properties(
    ${core_sources}
    shelf.cpp shelfimages.cpp desktopinstance.cpp readerlaunch.cpp covers.cpp booklookup.cpp
    reader.cpp readerindex.cpp readerprocess.cpp readerrenderer.cpp readertext.cpp
    "${CMAKE_CURRENT_BINARY_DIR}/library_reader_qmltyperegistrations.cpp"
    PROPERTIES CXX_SCAN_FOR_MODULES ON)
foreach(config IN LISTS CMAKE_CONFIGURATION_TYPES)
    set_source_files_properties(
        "${CMAKE_CURRENT_BINARY_DIR}/library_shelf_autogen/mocs_compilation_${config}.cpp"
        "${CMAKE_CURRENT_BINARY_DIR}/library_reader_autogen/mocs_compilation_${config}.cpp"
        PROPERTIES CXX_SCAN_FOR_MODULES ON)
endforeach()
target_link_libraries(library_reader PRIVATE reliquary_jobs library_core library_media Qt6::Quick)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    # The pinned Qt kit exposes Wayland shadow margins through QPA.
    target_link_libraries(library_reader PRIVATE Qt6::GuiPrivate)
    target_link_libraries(library_shelf PRIVATE Qt6::GuiPrivate)
endif()
# Keep the document engine in its own binary. The C++ linker supplies the
# runtime required by the static HarfBuzz dependency.
add_executable(library-render readerworker.c readerwire.h)
set_target_properties(library-render PROPERTIES AUTOMOC OFF AUTOUIC OFF LINKER_LANGUAGE CXX)
target_link_libraries(library-render PRIVATE MuPDF::fitz)
target_compile_definitions(library_layout PRIVATE LIBRARY_READER_WORKER="$<TARGET_FILE_NAME:library-render>")
add_dependencies(library_layout library-render)
target_link_libraries(library_shelf PUBLIC reliquary_jobs library_core library_media reliquary_desktopplugin reliquary_activation library_reader library_readerplugin Qt6::Quick Qt6::QuickControls2 Qt6::DBus)
include(../resources/artwork.cmake)
reliquary_add_desktop(library main.cpp)
target_compile_definitions(library PRIVATE LIBRARY_MCP="$<TARGET_FILE_NAME:library-mcp>")
add_dependencies(library library-mcp)
set_source_files_properties(main.cpp mcp.cpp mcpmedia.cpp PROPERTIES CXX_SCAN_FOR_MODULES ON)
qt_add_qml_module(library URI Library.App QML_FILES Main.qml ShelfHint.qml PopoverSurface.qml PopoverButton.qml ShelfPopover.qml PopoverFrame.qml ActionPopover.qml BookActions.qml BookSearch.qml Collections.qml CollectionPager.qml Bookshelf.qml NewBanner.qml WoodMaterial.qml WoodSurface.qml WoodButton.qml WindowEdges.qml ReaderWindow.qml ReaderControls.qml ReaderThemes.qml ReaderSwatch.qml
    ReaderPicker.qml ReaderStart.qml ReaderRecovery.qml DocumentWindow.qml DocumentFrame.qml DocumentSettings.qml DocumentOptions.qml DocumentCanvas.qml DocumentStrip.qml DocumentImage.qml DocumentOverview.qml DocumentLayout.qml DocumentChoice.qml)
target_link_libraries(library PRIVATE library_shelf library_core reliquary_mcp)
set_target_properties(library-render library-mcp library-position PROPERTIES DEBUG_POSTFIX d)
