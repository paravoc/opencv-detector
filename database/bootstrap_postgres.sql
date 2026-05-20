\set ON_ERROR_STOP on

\if :{?app_user}
\else
\set app_user opencv_detector
\endif

\if :{?app_password}
\else
\set app_password opencv_detector
\endif

\if :{?db_name}
\else
\set db_name opencv_detector
\endif

SELECT format(
$sql$
DO $body$
BEGIN
    IF NOT EXISTS (SELECT 1 FROM pg_catalog.pg_roles WHERE rolname = %L) THEN
        CREATE ROLE %I LOGIN PASSWORD %L;
    ELSE
        ALTER ROLE %I WITH LOGIN PASSWORD %L;
    END IF;
END
$body$;
$sql$,
:'app_user',
:'app_user',
:'app_password',
:'app_user',
:'app_password') \gexec

SELECT format('CREATE DATABASE %I OWNER %I', :'db_name', :'app_user')
WHERE NOT EXISTS (
    SELECT 1
    FROM pg_database
    WHERE datname = :'db_name'
) \gexec

SELECT format('ALTER DATABASE %I OWNER TO %I', :'db_name', :'app_user') \gexec

\connect :db_name

CREATE EXTENSION IF NOT EXISTS vector;
