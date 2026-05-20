create extension if not exists vector;

create table if not exists person_profiles (
    id bigserial primary key,
    full_name text not null unique,
    department text not null default '',
    role text not null default '',
    access_level text not null default '',
    card_id text not null default '',
    preview_image_path text not null default '',
    embedding vector(64) not null,
    updated_at timestamptz not null default now()
);

create table if not exists recognition_events (
    id bigserial primary key,
    occurred_at timestamptz not null default now(),
    camera_id integer not null,
    camera_name text not null,
    person_name text not null,
    department text not null default '',
    role text not null default '',
    access_level text not null default '',
    similarity double precision not null,
    recognized boolean not null,
    portrait_path text not null default '',
    snapshot_path text not null default '',
    message text not null
);

create index if not exists idx_person_profiles_embedding
on person_profiles using ivfflat (embedding vector_cosine_ops) with (lists = 100);

create index if not exists idx_recognition_events_occurred_at
on recognition_events (occurred_at desc);
