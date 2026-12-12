CREATE TABLE devices (
    id TEXT PRIMARY KEY NOT NULL,
    name TEXT NOT NULL,
    created_at INTEGER NOT NULL DEFAULT (unixepoch())
) STRICT;

CREATE TABLE viewers (
    id TEXT PRIMARY KEY NOT NULL,
    name TEXT NOT NULL,
    created_at INTEGER NOT NULL DEFAULT (unixepoch())
) STRICT;

CREATE TABLE credentials (
    token_hash BLOB PRIMARY KEY NOT NULL
        CHECK (length(token_hash) = 32),

    device_id TEXT REFERENCES devices(id) ON DELETE CASCADE,
    viewer_id TEXT REFERENCES viewers(id) ON DELETE CASCADE,

    created_at INTEGER NOT NULL DEFAULT (unixepoch()),
    revoked_at INTEGER,

    CHECK (
        (device_id IS NOT NULL AND viewer_id IS NULL)
        OR
        (device_id IS NULL AND viewer_id IS NOT NULL)
    )
) STRICT;

CREATE TABLE device_permissions (
    viewer_id TEXT NOT NULL
        REFERENCES viewers(id) ON DELETE CASCADE,

    device_id TEXT NOT NULL
        REFERENCES devices(id) ON DELETE CASCADE,

    created_at INTEGER NOT NULL DEFAULT (unixepoch()),

    PRIMARY KEY (viewer_id, device_id)
) STRICT;

CREATE INDEX credentials_device_id_idx
    ON credentials(device_id);

CREATE INDEX credentials_viewer_id_idx
    ON credentials(viewer_id);

CREATE INDEX device_permissions_device_id_idx
    ON device_permissions(device_id);
