file(MAKE_DIRECTORY "${LRE_SOURCE_MANIFEST_DIR}")

file(COPY_FILE
    "${LRE_WORK_MANIFEST_DIR}/assets.meta_lynxmanifest"
    "${LRE_SOURCE_MANIFEST_DIR}/assets.meta_lynxmanifest"
    ONLY_IF_DIFFERENT
)

if(EXISTS "${LRE_WORK_MANIFEST_DIR}/scenes.meta_lynxmanifest")
    file(COPY_FILE
        "${LRE_WORK_MANIFEST_DIR}/scenes.meta_lynxmanifest"
        "${LRE_SOURCE_MANIFEST_DIR}/scenes.meta_lynxmanifest"
        ONLY_IF_DIFFERENT
    )
endif()
