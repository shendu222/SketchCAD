declare global {
  interface Window {
    // 运行时后端地址注入点：由部署环境（网关/Compose/全局脚本）在应用加载前写入，
    // 优先级高于构建期 VITE_API_BASE_URL，避免为切换后端重新构建前端。
    __SKETCHCAD_API_BASE_URL__?: string;
  }
}

export const DEFAULT_API_BASE_URL = 'http://127.0.0.1:18080';

export function resolveApiBaseUrl(): string {
  if (typeof window !== 'undefined' && window.__SKETCHCAD_API_BASE_URL__) {
    return window.__SKETCHCAD_API_BASE_URL__;
  }
  return (import.meta.env && import.meta.env.VITE_API_BASE_URL) || DEFAULT_API_BASE_URL;
}

export const API_BASE_URL = resolveApiBaseUrl();

export const DEFAULT_DRAWING_ID = 'drawing-1';
export const POLL_INTERVAL_MS = 1200;
// M10：SSE 推送优先，轮询保留为降级路径。
export const SSE_RECONNECT_BASE_MS = 500;
export const SSE_RECONNECT_MAX_MS = 8000;
