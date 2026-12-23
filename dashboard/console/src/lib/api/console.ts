/** The console backend's API. */
import { request } from './http.ts';
import type {
  Activity,
  Access,
  Bands,
  BenchEstimateAnswer,
  BenchOptions,
  BenchPreset,
  BenchRun,
  BenchSpec,
  Catalogue,
  HistoryPoint,
  LabExperiment,
  LabOptions,
  LogLine,
  Machine,
  Model,
  PlanRequest,
  PlanResponse,
  PowerDayDetail,
  PowerDays,
  PowerHour,
  PowerToday,
  Preset,
  PresetFile,
  SavedSettings,
  ServerInfo,
  ServerKeys,
  SettingValues,
  StorageItem,
  Tariff,
} from './types.ts';

const q = encodeURIComponent;

export const signIn = (token: string) => request<void>('POST', '/api/session', { token });
export const signOut = () => request<void>('DELETE', '/api/session');

export const access = {
  get: () => request<Access>('GET', '/api/access'),
  useToken: (token: string) => request<Access>('PUT', '/api/access', { auth: 'token', token }),
  /** confirmOpen is required when the console listens beyond this machine */
  turnOff: (confirmOpen: boolean) =>
    request<Access>('PUT', '/api/access', { auth: 'off', confirm_open: confirmOpen }),
};
/** Every call answers with all of it, as it now is. */
export const keys = {
  get: () => request<ServerKeys>('GET', '/api/keys'),
  add: (name: string, key: string) => request<ServerKeys>('POST', '/api/keys', { name, key }),
  update: (id: string, change: { enabled: boolean }) =>
    request<ServerKeys>('PATCH', `/api/keys/${q(id)}`, change),
  remove: (id: string) => request<ServerKeys>('DELETE', `/api/keys/${q(id)}`),
  require: (on: boolean) => request<ServerKeys>('PUT', '/api/keys/require', { require: on }),
  /** A new console admin token; the answer holds no token */
  regenerateAdmin: () => request<ServerKeys>('POST', '/api/keys/admin/regenerate', {}),
};
export const storage = () => request<{ items: StorageItem[] }>('GET', '/api/storage').then((r) => r.items);

export const machine = () => request<Machine>('GET', '/api/machine');
export const models = () => request<{ models: Model[] }>('GET', '/api/models').then((r) => r.models);

export const server = {
  get: () => request<ServerInfo>('GET', '/api/server'),
  launch: (model_id: string) => request<void>('POST', '/api/server/launch', { model_id }),
  restart: () => request<void>('POST', '/api/server/restart', { drain_timeout_s: 120 }),
  /** A restart that serves another model next. It goes back to the running one when the new one does not start. */
  switchTo: (model_id: string) =>
    request<void>('POST', '/api/server/restart', { drain_timeout_s: 120, model_id }),
  stop: () => request<void>('POST', '/api/server/stop', {}),
  cancel: () => request<void>('POST', '/api/server/cancel', {}),
};

export const history = (sinceMs: number) =>
  request<{ points: HistoryPoint[] }>('GET', `/api/history?since_ms=${Math.floor(sinceMs)}`).then(
    (r) => r.points,
  );
export const activity = (limit = 50) =>
  request<{ entries: Activity[] }>('GET', `/api/activity?limit=${limit}`).then((r) => r.entries);
export const bands = (modelId: string) => request<Bands>('GET', `/api/bands?model_id=${q(modelId)}`);

export const catalogue = (modelId: string) =>
  request<Catalogue>('GET', `/api/catalogue?model_id=${q(modelId)}`);

export const settings = {
  get: (modelId: string) => request<SavedSettings>('GET', `/api/settings/${q(modelId)}`),
  save: (modelId: string, base_version: number, values: SettingValues) =>
    request<SavedSettings>('PUT', `/api/settings/${q(modelId)}`, { base_version, values }),
  undo: (modelId: string) => request<SavedSettings>('POST', `/api/settings/${q(modelId)}/undo`, {}),
};

export const plan = (body: PlanRequest, signal?: AbortSignal) =>
  request<PlanResponse>('POST', '/api/plan', body, signal);

export const presets = {
  list: (modelId: string) =>
    request<{ presets: Preset[] }>('GET', `/api/presets?model_id=${q(modelId)}`).then((r) => r.presets),
  create: (modelId: string, file: PresetFile, makeActive: boolean) =>
    request<Preset>('POST', '/api/presets', { ...file, model_id: modelId, make_active: makeActive }),
  update: (id: string, change: { name?: string; hidden?: boolean }) =>
    request<Preset>('PATCH', `/api/presets/${q(id)}`, change),
  remove: (id: string) => request<void>('DELETE', `/api/presets/${q(id)}`),
  importFile: (file_name: string, content: unknown, model_id: string) =>
    request<{ preset: Preset; filed_under: string }>('POST', '/api/presets/import', {
      file_name,
      content,
      model_id,
    }),
  apply: (id: string, model_id: string, base_version: number, changes: SettingValues, total: number) =>
    request<SavedSettings>('POST', `/api/presets/${q(id)}/apply`, {
      model_id,
      base_version,
      changes,
      total,
    }),
};

export const power = {
  today: () => request<PowerToday>('GET', '/api/power/today'),
  /** Local dates, both included */
  days: (from: string, to: string) => request<PowerDays>('GET', `/api/power/days?from=${from}&to=${to}`),
  day: (date: string) => request<PowerDayDetail>('GET', `/api/power/days/${q(date)}`),
  hour: () => request<PowerHour>('GET', '/api/power/hour'),
  tariff: () => request<Tariff>('GET', '/api/power/tariff'),
  setTariff: (t: Tariff) => request<Tariff>('PUT', '/api/power/tariff', t),
};

export const logs = (limit = 500) =>
  request<{ lines: LogLine[] }>('GET', `/api/logs?limit=${limit}`).then((r) => r.lines);

export const bench = {
  runs: (modelId: string) =>
    request<{ runs: BenchRun[] }>('GET', `/api/bench/runs?model_id=${q(modelId)}`).then((r) => r.runs),
  options: () => request<BenchOptions>('GET', '/api/bench/options'),
  start: (body: { model_id: string; preset_id: string | null; bench_preset_id: string }) =>
    request<{ run_id: number }>('POST', '/api/bench/runs', body),
  presets: (modelId: string) =>
    request<{ presets: BenchPreset[] }>('GET', `/api/bench/presets?model_id=${q(modelId)}`).then(
      (r) => r.presets,
    ),
  createPreset: (name: string, spec: BenchSpec) =>
    request<BenchPreset>('POST', '/api/bench/presets', { name, spec }),
  updatePreset: (id: string, name: string, spec: BenchSpec) =>
    request<BenchPreset>('PUT', `/api/bench/presets/${q(id)}`, { name, spec }),
  removePreset: (id: string) => request<void>('DELETE', `/api/bench/presets/${q(id)}`),
  estimate: (model_id: string, spec: BenchSpec, signal?: AbortSignal) =>
    request<BenchEstimateAnswer>('POST', '/api/bench/estimate', { model_id, spec }, signal),
  cancel: (runId: number) => request<void>('POST', `/api/bench/runs/${runId}/cancel`, {}),
  importFile: (file_name: string, content: unknown) =>
    request<BenchRun>('POST', '/api/bench/import', { file_name, content }),
  exportUrl: (runId: number) => `/api/bench/runs/${runId}/export.json`,
  reportUrl: (runId: number, against: number | null) =>
    `/api/bench/runs/${runId}/report.html${against === null ? '' : `?against=${against}`}`,
};

export const lab = {
  list: (modelId: string) =>
    request<{ experiments: LabExperiment[] }>('GET', `/api/lab/experiments?model_id=${q(modelId)}`).then(
      (r) => r.experiments,
    ),
  options: (modelId: string) => request<LabOptions>('GET', `/api/lab/options?model_id=${q(modelId)}`),
  start: (body: { model_id: string; key: string; baseline: string; candidate: string; corpus_id: string }) =>
    request<{ experiment_id: string }>('POST', '/api/lab/experiments', body),
  remove: (id: string) => request<void>('DELETE', `/api/lab/experiments/${q(id)}`),
};
