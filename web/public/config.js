// 运行时后端地址注入点。
// 部署时（网关 / 反向代理 / 全栈 Compose）可将本文件内容替换为：
//   window.__SKETCHCAD_API_BASE_URL__ = 'http://sketchcad-backend:18080';
// 未设置时，前端回退到构建期 VITE_API_BASE_URL 或默认地址，无需重新构建前端。
window.__SKETCHCAD_API_BASE_URL__ = window.__SKETCHCAD_API_BASE_URL__ || '';
