import { ADMIN_ACCOUNTS_PATH, ADMIN_FLAGS_PATH, adminAccounts, adminFlags } from "./admin.js";
import { handleBackend, statelessBackend } from "./backend/index.js";
import { importData } from "./import.js";
import { qtJson } from "./qjson.js";
import { handleWebApi, isWebApiPath } from "./webapi/index.js";
import { ADMIN_SHADERS_PATH, adminShaders, handleShaders, SHADERS_PATH } from "../shaders/routes.js";

// One hostname serves the WebSocket, shadNet's WebAPI and backend.py. A path one of the WebAPI's
// routes takes, or under one of its prefixes (/v1/, /v2/, /v3/, /2.0/, /vl/, and /status itself),
// is the WebAPI's; everything else is backend.py's.

const IMPORT_PATH = "/admin/v1/import";
const isAdminAccounts = (path) => path === ADMIN_ACCOUNTS_PATH || path.startsWith(`${ADMIN_ACCOUNTS_PATH}/`);
const isAdminShaders = (path) => path === ADMIN_SHADERS_PATH || path.startsWith(`${ADMIN_SHADERS_PATH}/`);
const isShaders = (path) => path.startsWith(SHADERS_PATH);

// In the Worker: what it answers without the Hub, or null.
export async function answerWithoutHub(request, url) {
    if (url.pathname === IMPORT_PATH || url.pathname === ADMIN_FLAGS_PATH || isAdminAccounts(url.pathname) || isAdminShaders(url.pathname) || isShaders(url.pathname)) return null;
    if (isWebApiPath(request.method, url.pathname)) {
        return url.pathname === "/status" ? qtJson(200, { ok: true, service: "shadnet-webapi" }) : null;
    }
    return statelessBackend(request, url);
}

// In the Hub.
export function handleHttp(hub, request) {
    const url = new URL(request.url);
    if (url.pathname === IMPORT_PATH) return importData(hub, request);
    if (isAdminAccounts(url.pathname)) return adminAccounts(hub, request);
    if (url.pathname === ADMIN_FLAGS_PATH) return adminFlags(hub, request);
    if (isAdminShaders(url.pathname)) return adminShaders(hub, request);
    if (isShaders(url.pathname)) return handleShaders(hub, request, url);
    if (isWebApiPath(request.method, url.pathname)) return handleWebApi(hub, request, url);
    return handleBackend(hub, request, url);
}
