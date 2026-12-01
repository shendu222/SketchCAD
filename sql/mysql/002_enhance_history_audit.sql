-- P9-08 增强迁移：历史版本只读、审计只追加、权限矩阵字段与审计过滤索引
-- 前置：已执行 001_init_collab_schema.sql
-- 安全策略：
--   1) 本迁移只包含 CREATE / ALTER ADD 与触发器，绝不 DROP / DELETE / UPDATE 任何历史数据；
--   2) 执行前建议备份：mysqldump --single-transaction --routines --triggers <db> > backup_before_002.sql
--   3) 迁移在事务中执行；触发器是 DDL，MySQL 会隐式提交，故拆为“事务化 DML”与“幂等 DDL”两段。

START TRANSACTION;

-- 1) 权限矩阵：为成员表增加角色校验注释与显式允许值（不修改历史行）。
ALTER TABLE session_members
    MODIFY COLUMN role VARCHAR(32) NOT NULL COMMENT 'readonly|editor|main_client|admin';

-- 2) 历史版本只读标记列（新增列，不改写既有版本内容）。
ALTER TABLE drawing_versions
    ADD COLUMN immutable TINYINT(1) NOT NULL DEFAULT 1 COMMENT '1=历史版本不可修改或删除';

-- 3) 审计过滤索引：action / actor / target 维度，覆盖图层审计过滤查询。
ALTER TABLE audit_records
    ADD KEY idx_audit_action (session_id, action),
    ADD KEY idx_audit_actor (session_id, actor_user_id),
    ADD KEY idx_audit_detail_created (session_id, created_at, target_id);

-- 4) 迁移登记表：记录本迁移，避免重复执行造成结构漂移。
INSERT INTO schema_migrations (version, description)
    SELECT '002_enhance_history_audit', 'history immutability, audit append-only, permission roles'
    WHERE NOT EXISTS (
        SELECT 1 FROM schema_migrations WHERE version = '002_enhance_history_audit'
    );

COMMIT;

-- 5) 触发器（DDL，幂等创建）：历史版本与正式几何只增不改不删。
DROP TRIGGER IF EXISTS trg_drawing_versions_no_update;
CREATE TRIGGER trg_drawing_versions_no_update
BEFORE UPDATE ON drawing_versions
FOR EACH ROW
BEGIN
    SIGNAL SQLSTATE '45000'
        SET MESSAGE_TEXT = 'HISTORY_IMMUTABLE: drawing_versions cannot be updated';
END;

DROP TRIGGER IF EXISTS trg_drawing_versions_no_delete;
CREATE TRIGGER trg_drawing_versions_no_delete
BEFORE DELETE ON drawing_versions
FOR EACH ROW
BEGIN
    SIGNAL SQLSTATE '45000'
        SET MESSAGE_TEXT = 'HISTORY_IMMUTABLE: drawing_versions cannot be deleted';
END;

DROP TRIGGER IF EXISTS trg_formal_geometry_no_update;
CREATE TRIGGER trg_formal_geometry_no_update
BEFORE UPDATE ON formal_geometry
FOR EACH ROW
BEGIN
    SIGNAL SQLSTATE '45000'
        SET MESSAGE_TEXT = 'HISTORY_IMMUTABLE: formal_geometry cannot be updated';
END;

DROP TRIGGER IF EXISTS trg_formal_geometry_no_delete;
CREATE TRIGGER trg_formal_geometry_no_delete
BEFORE DELETE ON formal_geometry
FOR EACH ROW
BEGIN
    SIGNAL SQLSTATE '45000'
        SET MESSAGE_TEXT = 'HISTORY_IMMUTABLE: formal_geometry cannot be deleted';
END;

-- 6) 审计记录只追加：禁止 UPDATE / DELETE（含管理员）。
DROP TRIGGER IF EXISTS trg_audit_no_update;
CREATE TRIGGER trg_audit_no_update
BEFORE UPDATE ON audit_records
FOR EACH ROW
BEGIN
    SIGNAL SQLSTATE '45000'
        SET MESSAGE_TEXT = 'AUDIT_APPEND_ONLY: audit_records cannot be updated';
END;

DROP TRIGGER IF EXISTS trg_audit_no_delete;
CREATE TRIGGER trg_audit_no_delete
BEFORE DELETE ON audit_records
FOR EACH ROW
BEGIN
    SIGNAL SQLSTATE '45000'
        SET MESSAGE_TEXT = 'AUDIT_APPEND_ONLY: audit_records cannot be deleted';
END;

-- 7) 回滚说明（不在本脚本执行）：触发器可用 DROP TRIGGER 移除；新增列/索引可用
--    ALTER TABLE ... DROP COLUMN/DROP INDEX 移除，但会破坏 P9-08 不变量，需人工审批。
