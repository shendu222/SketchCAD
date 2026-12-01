-- P9-03: SketchCAD 三端共用协同权威数据模型
-- 可重复执行：全部使用 CREATE TABLE IF NOT EXISTS / INSERT IGNORE，不执行 DROP/DELETE。
-- 凭据不写入本文件；连接参数由部署环境通过配置或 env 注入。

CREATE TABLE IF NOT EXISTS schema_migrations (
    version VARCHAR(32) NOT NULL PRIMARY KEY,
    description VARCHAR(255) NOT NULL,
    applied_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci;

INSERT IGNORE INTO schema_migrations (version, description)
VALUES ('001_init_collab_schema', 'P9-03 initial collaboration authority schema');

CREATE TABLE IF NOT EXISTS users (
    user_id VARCHAR(64) NOT NULL PRIMARY KEY,
    display_name VARCHAR(255) NOT NULL,
    created_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci;

CREATE TABLE IF NOT EXISTS drawings (
    drawing_id VARCHAR(64) NOT NULL PRIMARY KEY,
    title VARCHAR(255) NOT NULL,
    current_revision BIGINT NOT NULL DEFAULT 0,
    content_hash VARCHAR(128) NOT NULL DEFAULT '',
    created_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
    updated_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP ON UPDATE CURRENT_TIMESTAMP
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci;

CREATE TABLE IF NOT EXISTS drawing_versions (
    version_id VARCHAR(64) NOT NULL PRIMARY KEY,
    drawing_id VARCHAR(64) NOT NULL,
    revision BIGINT NOT NULL,
    created_by VARCHAR(64) NOT NULL,
    created_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
    UNIQUE KEY uq_drawing_version (drawing_id, revision),
    KEY idx_drawing_versions_drawing (drawing_id),
    CONSTRAINT fk_versions_drawing FOREIGN KEY (drawing_id) REFERENCES drawings(drawing_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci;

CREATE TABLE IF NOT EXISTS formal_geometry (
    geometry_id VARCHAR(64) NOT NULL PRIMARY KEY,
    drawing_id VARCHAR(64) NOT NULL,
    revision BIGINT NOT NULL,
    geometry_json LONGTEXT NOT NULL,
    content_hash VARCHAR(128) NOT NULL,
    created_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
    UNIQUE KEY uq_formal_geometry_drawing_revision (drawing_id, revision),
    CONSTRAINT fk_formal_geometry_version FOREIGN KEY (drawing_id, revision)
        REFERENCES drawing_versions(drawing_id, revision)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci;

CREATE TABLE IF NOT EXISTS collab_sessions (
    session_id VARCHAR(64) NOT NULL PRIMARY KEY,
    drawing_id VARCHAR(64) NOT NULL,
    main_client_id VARCHAR(64) NOT NULL,
    main_user_id VARCHAR(64) NOT NULL,
    created_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
    updated_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP ON UPDATE CURRENT_TIMESTAMP,
    KEY idx_sessions_drawing (drawing_id),
    CONSTRAINT fk_sessions_drawing FOREIGN KEY (drawing_id) REFERENCES drawings(drawing_id),
    CONSTRAINT fk_sessions_main_user FOREIGN KEY (main_user_id) REFERENCES users(user_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci;

CREATE TABLE IF NOT EXISTS session_members (
    session_id VARCHAR(64) NOT NULL,
    user_id VARCHAR(64) NOT NULL,
    client_id VARCHAR(64) NOT NULL,
    role VARCHAR(32) NOT NULL,
    joined_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
    PRIMARY KEY (session_id, user_id, client_id),
    KEY idx_members_user (user_id),
    CONSTRAINT fk_members_session FOREIGN KEY (session_id) REFERENCES collab_sessions(session_id),
    CONSTRAINT fk_members_user FOREIGN KEY (user_id) REFERENCES users(user_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci;

CREATE TABLE IF NOT EXISTS pending_layers (
    layer_id VARCHAR(64) NOT NULL PRIMARY KEY,
    session_id VARCHAR(64) NOT NULL,
    owner_user_id VARCHAR(64) NOT NULL,
    owner_client_id VARCHAR(64) NOT NULL,
    display_name VARCHAR(255) NOT NULL,
    color VARCHAR(32) NOT NULL DEFAULT '',
    line_style VARCHAR(32) NOT NULL DEFAULT '',
    created_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
    KEY idx_pending_layers_session (session_id),
    CONSTRAINT fk_layers_session FOREIGN KEY (session_id) REFERENCES collab_sessions(session_id),
    CONSTRAINT fk_layers_owner FOREIGN KEY (owner_user_id) REFERENCES users(user_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci;

CREATE TABLE IF NOT EXISTS pending_changes (
    change_id VARCHAR(64) NOT NULL PRIMARY KEY,
    session_id VARCHAR(64) NOT NULL,
    layer_id VARCHAR(64) NOT NULL,
    author_user_id VARCHAR(64) NOT NULL,
    author_client_id VARCHAR(64) NOT NULL,
    payload_json LONGTEXT NOT NULL,
    idempotency_key VARCHAR(128) NOT NULL,
    expected_revision BIGINT NOT NULL,
    status VARCHAR(32) NOT NULL DEFAULT 'pending',
    created_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
    resolved_at DATETIME NULL DEFAULT NULL,
    UNIQUE KEY uq_pending_idempotency (session_id, idempotency_key),
    KEY idx_pending_session_status (session_id, status),
    CONSTRAINT fk_changes_session FOREIGN KEY (session_id) REFERENCES collab_sessions(session_id),
    CONSTRAINT fk_changes_layer FOREIGN KEY (layer_id) REFERENCES pending_layers(layer_id),
    CONSTRAINT fk_changes_author FOREIGN KEY (author_user_id) REFERENCES users(user_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci;

CREATE TABLE IF NOT EXISTS audit_records (
    audit_id VARCHAR(64) NOT NULL PRIMARY KEY,
    session_id VARCHAR(64) NOT NULL,
    action VARCHAR(64) NOT NULL,
    actor_user_id VARCHAR(64) NOT NULL,
    actor_client_id VARCHAR(64) NOT NULL,
    target_id VARCHAR(128) NOT NULL,
    detail_json TEXT NULL,
    created_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
    KEY idx_audit_session_time (session_id, created_at),
    KEY idx_audit_target (target_id),
    CONSTRAINT fk_audit_session FOREIGN KEY (session_id) REFERENCES collab_sessions(session_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci;

CREATE TABLE IF NOT EXISTS export_records (
    export_id VARCHAR(64) NOT NULL PRIMARY KEY,
    drawing_id VARCHAR(64) NOT NULL,
    revision BIGINT NOT NULL,
    format VARCHAR(32) NOT NULL,
    destination VARCHAR(512) NOT NULL,
    requested_by VARCHAR(64) NOT NULL,
    content_hash VARCHAR(128) NOT NULL,
    exported_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
    KEY idx_exports_drawing_revision (drawing_id, revision),
    CONSTRAINT fk_exports_version FOREIGN KEY (drawing_id, revision)
        REFERENCES drawing_versions(drawing_id, revision),
    CONSTRAINT fk_exports_requester FOREIGN KEY (requested_by) REFERENCES users(user_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci;

CREATE TABLE IF NOT EXISTS stdpart_template_versions (
    template_id VARCHAR(128) NOT NULL,
    version VARCHAR(64) NOT NULL,
    catalog_json LONGTEXT NOT NULL,
    content_hash VARCHAR(128) NOT NULL,
    created_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
    PRIMARY KEY (template_id, version)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci;
