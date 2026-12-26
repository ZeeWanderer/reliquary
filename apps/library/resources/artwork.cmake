# Keep the paths beneath qrc:/resources/ identical to the source tree.
# Fixed radii and slice widths are in logical points in the SVG view boxes.
reliquary_artwork(library_shelf library_artwork "${CMAKE_CURRENT_LIST_DIR}/artwork.qrc")
qt_add_shaders(library_shelf cabinet PREFIX "/resources"
    BASE "${CMAKE_CURRENT_LIST_DIR}" ${reliquary_shader_targets}
    FILES "${CMAKE_CURRENT_LIST_DIR}/wood/cabinet.frag"
          "${CMAKE_CURRENT_LIST_DIR}/reader/page-turn.frag")
