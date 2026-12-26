# A launch during an update must never pair a new adapter with an old
# protocol. Only our own two files need to be built and published together.
file(SHA256 "${bridge}" adapter_digest)
configure_file("${CMAKE_CURRENT_LIST_DIR}/launch.py" "${launcher}"
    FILE_PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE @ONLY)
