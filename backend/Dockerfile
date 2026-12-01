# SketchCAD 后端容器镜像（构建上下文 = 项目根目录，通过 -f backend/Dockerfile 使用）。
# 后端以子目录方式引入根工程，仅构建 sketchcad_core + sketchcad_backend，不引入桌面 UI。
FROM ubuntu:24.04 AS build

ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends \
    build-essential \
    cmake \
    ninja-build \
    qt6-base-dev \
    qt6-declarative-dev \
    qt6-tools-dev \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /src
COPY . .

# 根工程在 SKETCHCAD_CORE_ONLY=ON 时只构建 core（含 collab 适配层）与依赖；
# backend/CMakeLists.txt 通过 add_subdirectory 复用，编译期路径指向 /src 下的资源。
RUN cmake -S backend -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
    && cmake --build build

FROM ubuntu:24.04

ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends \
    libqt6core6 \
    libqt6gui6 \
    libqt6network6 \
    libqt6qml6 \
    libqt6sql6 \
    && rm -rf /var/lib/apt/lists/*

# 保持与编译期一致的文件路径（编译期路径为 /src/...）。
WORKDIR /src
COPY --from=build /src/build/sketchcad_backend /src/sketchcad_backend
COPY --from=build /src/config/command_catalog.json /src/config/command_catalog.json
COPY --from=build /src/data/stdpart /src/data/stdpart
COPY --from=build /src/backend/config/test_users.json /src/backend/config/test_users.json

# 无 GUI 服务环境使用 offscreen 平台。
ENV QT_QPA_PLATFORM=offscreen
EXPOSE 18080
CMD ["/src/sketchcad_backend"]
