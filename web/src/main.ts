import './styles.css';
import { ApiClient } from './api';
import { AppStore } from './state';
import { WebGLRenderer, geometryVertices } from './webgl';
import { mountApp } from './ui';

const root = document.getElementById('app');
if (!root) {
  throw new Error('#app not found');
}

const api = new ApiClient();
const store = new AppStore();
const app = mountApp(root, api, store, (canvas) => new WebGLRenderer(canvas));

// E2E 调试出口：只读引用，便于断言 WebGL 顶点与交互状态，不改变业务行为。
(window as unknown as { __sketchcadDebug?: unknown }).__sketchcadDebug = {
  store,
  api,
  ...app,
  // 只读顶点计算入口：E2E 用它断言 WebGL 顶点与 PC 同命令一致。
  geometryVertices,
};
