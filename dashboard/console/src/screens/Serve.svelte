<script lang="ts">
  /** Is it healthy? Is it fast for what it is? Where does the time go? */
  import Alert from '../components/Alert.svelte';
  import AlertAction from '../components/AlertAction.svelte';
  import ActivityList from '../components/ActivityList.svelte';
  import Dialog from '../components/Dialog.svelte';
  import Icon from '../components/Icon.svelte';
  import PageHead from '../components/PageHead.svelte';
  import Tile from '../components/Tile.svelte';
  import { token } from '../design/tokens.gen.ts';
  import * as api from '../lib/api/console.ts';
  import type { SlotInfo } from '../lib/api/types.ts';
  import ChartCard from '../lib/charts/ChartCard.svelte';
  import FloorBar from '../lib/charts/FloorBar.svelte';
  import SplitBar from '../lib/charts/SplitBar.svelte';
  import TimeChart, { type Series } from '../lib/charts/TimeChart.svelte';
  import * as f from '../lib/format/format.ts';
  import { totalWatts } from '../lib/logic/cost.ts';
  import { getApp } from '../lib/state/app.svelte.ts';
  import { glide } from '../lib/motion.ts';
  import { WINDOW_MS } from '../lib/state/history.ts';
  import { href } from '../lib/state/route.ts';
  import { ServeState } from './serve.svelte.ts';

  const app = getApp();
  const s = new ServeState(app);
  let confirm = $state<'stop' | 'restart' | 'switch' | null>(null);
  let target = $state<string | null>(null);
  let breakdown = $state(false);
  let showStreams = $state(false);

  $effect(() => {
    if (app.live && app.modelId) void s.load(app.modelId);
  });

  const t = $derived(app.tick);
  // The live numbers glide to each new value (twice a second) instead of jumping.
  const genShown = glide(() => app.genTokS);
  const stepShown = glide(() => t?.step_ms?.p50 ?? null);
  const server = $derived(app.server);
  const starting = $derived(
    server !== null && ['loading', 'warming', 'restarting', 'draining', 'stopping'].includes(server.state),
  );
  /** A benchmark or an experiment holds the server: stop and restart wait for it (the backend answers 409). */
  const heldBy = $derived(server?.busy ?? null);
  const heldWhy = $derived(heldBy === null ? null : `A ${heldBy} is using the server. Cancel it first.`);
  const heldScreen = $derived(heldBy?.startsWith('lab') ? 'lab' : 'benchmarks');

  /** The models a switch can go to */
  const others = $derived(app.models.filter((m) => m.servable && m.id !== server?.model_id));
  function askSwitch(): void {
    target = others.length === 1 ? (others[0]?.id ?? null) : null;
    confirm = 'switch';
  }

  // A server that does not end on Stop: a second stop after the backend's wait (ServerControl::kKillAfter, 5 s) kills it.
  const KILL_AFTER_MS = 5000;
  let stoppingSince = $state<number | null>(null);
  let clockMs = $state(Date.now());
  $effect(() => {
    if (server?.state !== 'stopping') stoppingSince = null;
    else if (stoppingSince === null) stoppingSince = Date.now();
  });
  $effect(() => {
    if (stoppingSince === null) return;
    const timer = setInterval(() => (clockMs = Date.now()), 1000);
    return () => clearInterval(timer);
  });
  const canKill = $derived(stoppingSince !== null && clockMs - stoppingSince >= KILL_AFTER_MS);
  /** "Reading the weights, 12.3 of 45.0 GB · about 40 s left"; the sizes only while the weights come in */
  const loadText = $derived.by(() => {
    const l = server?.load;
    if (!l) return null;
    const sizes = l.done_gb < l.total_gb ? `, ${f.fixed(l.done_gb, 1)} of ${f.fixed(l.total_gb, 1)} GB` : '';
    return `${l.stage}${sizes}${l.eta_s === null ? '' : ` · about ${f.duration(l.eta_s)} left`}`;
  });
  const cardText = $derived(f.cardsText(app.cards));
  const upS = $derived(
    server?.started_at_ms && t ? Math.max(0, (t.t_ms - server.started_at_ms) / 1000) : null,
  );
  const sub = $derived(
    [
      app.modelId ? `${app.modelId} on ${cardText}` : null,
      upS !== null ? `up ${f.duration(upS)}` : null,
      app.power ? `${f.plural(app.power.requests_today, 'request')} today` : null,
    ]
      .filter(Boolean)
      .join(' · '),
  );

  const short = $derived(
    [
      app.modelId,
      app.machine?.cards[0] ? `${app.cards.length} × ${app.machine.cards[0].short}` : null,
      upS !== null ? `up ${f.duration(upS)}` : null,
    ]
      .filter(Boolean)
      .join(' · '),
  );

  const kv = $derived(t?.kv ?? null);
  const kvShare = $derived(kv && kv.pool_tokens > 0 ? kv.used_tokens / kv.pool_tokens : null);
  const kvParts = $derived.by(() => {
    if (!kv) return [];
    const parked = kv.parked_tokens ?? 0;
    const lent = kv.lent_tokens ?? 0;
    return [
      { id: 'use', label: 'in use', value: kv.used_tokens - parked, colour: token['data-kv-cache'] },
      { id: 'parked', label: 'parked prefix', value: parked, colour: token['data-tint-kv-parked'] },
      { id: 'lent', label: 'lent', value: lent, colour: token['data-other-soft'] },
      {
        id: 'free',
        label: 'free',
        value: kv.pool_tokens - kv.used_tokens - lent,
        colour: token['data-kv-cache-soft'],
      },
    ];
  });

  // The floor mark sits at 61% of the track, as in the reference, so the bar can pass it.
  const FLOOR_AT = 0.61;

  const times = $derived(app.history.map((p) => p.t_ms));
  const window15 = $derived.by((): [number, number] | null => {
    const end = app.history.at(-1)?.t_ms;
    return end === undefined ? null : [end - WINDOW_MS, end];
  });
  const rateSeries = $derived<Series[]>([
    {
      label: 'all streams',
      values: app.history.map((p) => p.gen_tok_s),
      colour: token['data-decode-model'],
    },
  ]);
  const floor = $derived(app.history.findLast((p) => p.decode_floor_ms !== null)?.decode_floor_ms ?? null);
  const stepSeries = $derived<Series[]>([
    {
      label: 'step p50',
      values: app.history.map((p) => p.step_ms_p50),
      colour: token['data-decode-model'],
      direct: 'step p50',
    },
    ...(floor === null
      ? []
      : [
          {
            label: 'floor',
            values: app.history.map((p) => p.decode_floor_ms),
            colour: token['data-other'],
            dash: [5, 4],
            direct: `floor ${f.ms(floor)}`,
          },
        ]),
  ]);
  const band = $derived(
    s.band && floor !== null
      ? {
          low: s.band.low_ratio * floor,
          high: s.band.high_ratio * floor,
          label: `usual band at ${f.plural(s.running.length, 'stream')}`,
        }
      : null,
  );
  /** One row a minute for the table view */
  const minutes = $derived(
    app.history.filter(
      (p, i) =>
        i === app.history.length - 1 ||
        Math.floor(p.t_ms / 60_000) !== Math.floor((app.history[i + 1]?.t_ms ?? 0) / 60_000),
    ),
  );

  const hasClients = $derived(s.running.some((x) => x.client != null));
  const limit = $derived(t?.queue.limit ?? null);
  const freeSlots = $derived(Math.max(0, s.slotCount - s.running.length));

  const stateText = (x: SlotInfo): string => {
    if (x.state === 'prefill' && x.prefill_tokens != null && x.prefill_total_tokens)
      return `prefill ${f.percent(x.prefill_tokens / x.prefill_total_tokens)}`;
    return x.state === 'paused' ? 'paused for recompute' : x.state;
  };

  const loopParts = $derived(
    s.loop
      ? [
          { id: 'prefill', label: 'prefill', value: s.loop.prefill, colour: token['data-weights-prompts'] },
          { id: 'restore', label: 'cache restore', value: s.loop.restore, colour: token['data-kv-cache'] },
          { id: 'decode', label: 'decode', value: s.loop.decode, colour: token['data-decode-model'] },
          { id: 'idle', label: 'idle', value: s.loop.idle, colour: token['data-other'] },
        ]
      : [],
  );
</script>

<PageHead title="Serve" {sub} {short} deskActions>
  {#snippet actions()}
    <a class="btn" href={href('logs')}>Open logs</a>
    {#if server?.state === 'stopped'}
      <a class="btn" href={href('configure')}>Configure</a>
      <button
        type="button"
        class="btn primary"
        disabled={s.busy || !app.modelId}
        onclick={() => s.act(() => api.server.launch(app.modelId ?? ''))}
      >
        <Icon name="play" />Launch
      </button>
    {:else if server?.state === 'loading'}
      <button type="button" class="btn danger" disabled={s.busy} onclick={() => s.act(api.server.cancel)}>
        Cancel
      </button>
    {:else}
      <button
        type="button"
        class="btn"
        disabled={s.busy || starting || heldBy !== null}
        title={heldWhy}
        onclick={() => (confirm = 'restart')}
      >
        <Icon name="restart" />Restart
      </button>
      {#if others.length > 0}
        <button
          type="button"
          class="btn"
          disabled={s.busy || starting || heldBy !== null}
          title={heldWhy}
          onclick={askSwitch}
        >
          Switch model
        </button>
      {/if}
      <button
        type="button"
        class="btn danger stop"
        disabled={s.busy || starting || heldBy !== null}
        title={heldWhy}
        onclick={() => (confirm = 'stop')}
      >
        Stop
      </button>
    {/if}
  {/snippet}
</PageHead>

{#if s.error}
  <Alert level="error" title="Nothing changed" text={s.error} ondismiss={() => (s.error = null)} />
{/if}
{#if server?.error}
  <Alert
    level="error"
    title="The server stopped at {f.clock(server.error.at_ms)}"
    text={server.error.message}
    details={server.error.log_line}
    assertive
  >
    {#snippet actions()}
      <a class="btn" href={href('logs')}>Open logs</a>
    {/snippet}
  </Alert>
{/if}
{#each app.alerts.filter((a) => a.code !== 'card_timeout' || !server?.error).slice(0, 3) as a (a.id)}
  <Alert
    level={a.level === 'error' ? 'error' : 'warning'}
    title="{a.title} · {f.clock(a.at_ms)}"
    text={a.text}
  >
    {#snippet actions()}<AlertAction alert={a} />{/snippet}
  </Alert>
{/each}
{#if server?.restart_pending}
  <Alert
    level="warning"
    title="{f.plural(server.pending_changes, 'change')} saved, not running yet"
    text="The server keeps running with the old settings until it restarts."
  >
    {#snippet actions()}
      <button
        type="button"
        class="btn"
        disabled={heldBy !== null}
        title={heldWhy}
        onclick={() => (confirm = 'restart')}
      >
        Restart now
      </button>
    {/snippet}
  </Alert>
{/if}

{#if heldBy !== null && server?.state !== 'stopped'}
  <Alert
    level="neutral"
    title="A {heldBy} is using the server"
    text="Stop and Restart wait until it ends; it puts the server back as it was. Cancel it to stop the server now."
  >
    {#snippet actions()}
      <a class="btn" href={href(heldScreen)}>Open {heldScreen === 'lab' ? 'Lab' : 'Benchmarks'}</a>
    {/snippet}
  </Alert>
{/if}

{#if server && starting && server.state !== 'draining'}
  <section class="card pad">
    <div class="spread">
      <h2>
        {server.state === 'warming' ? 'Warming up' : server.state === 'stopping' ? 'Stopping' : 'Starting'}
        {app.modelId}
      </h2>
      {#if server.load?.last_load_s}
        <span class="lbl num">the last load took {server.load.last_load_s} s</span>
      {/if}
    </div>
    {#if server.state === 'stopping'}
      <div class="spread">
        <span class="sub" role="status">
          {canKill
            ? 'It has not ended yet. Kill it now: replies in flight end with an error.'
            : 'Asked to stop: running replies end, then it exits.'}
        </span>
        {#if canKill}
          <button type="button" class="btn danger" disabled={s.busy} onclick={() => s.act(api.server.stop)}>
            Kill now
          </button>
        {/if}
      </div>
    {:else if server.load && loadText}
      <FloorBar
        value={server.load.total_gb > 0 ? server.load.done_gb / server.load.total_gb : 0}
        colour={token['data-weights-prompts']}
      />
      <span class="num" role="status">{loadText}</span>
    {:else}
      <span class="sub">The decode floor is measured during warm-up.</span>
    {/if}
  </section>
{:else if server?.state === 'stopped'}
  <section class="card pad empty">
    <h2>The server is stopped</h2>
    <p class="sub">
      Launch {app.modelId ?? 'a model'} with its saved settings{app.preset ? ` (${app.preset.label})` : ''},
      or change them first. Settings, presets, logs and the power history stay available.
    </p>
  </section>
{:else if server}
  {#if server.state === 'draining'}
    <Alert
      level="neutral"
      title="Waiting for {f.plural(s.running.length, 'running reply', 'running replies')} to finish"
      text="New requests are refused until the restart is done."
    />
  {/if}
  <div class="tiles">
    <Tile
      label="Decode step, p50"
      value={stepShown.current === null ? f.DASH : f.ms(stepShown.current)}
      sub={s.ratio === null
        ? t?.decode_floor_ms === null
          ? 'floor not measured by this engine'
          : 'no decode step yet'
        : `${f.ratio(s.ratio)} floor (${f.ms(t?.decode_floor_ms)})${
            s.bandState === null
              ? ''
              : s.bandState === 'usual'
                ? ' · usual band'
                : ` · ${s.bandState} its band`
          }`}
      short={s.ratio === null ? 'no floor yet' : `${f.ratio(s.ratio)} floor`}
      spoken={t?.step_ms
        ? `Decode step, ${f.fixed(t.step_ms.p50, 1)} milliseconds${s.ratio === null ? '' : `, ${f.fixed(s.ratio, 2)} times the floor`}`
        : 'Decode step, no value yet'}
      title="Where the loop's time goes"
      expanded={breakdown}
      onopen={() => (breakdown = !breakdown)}
    >
      {#snippet bar()}
        {#if s.ratio !== null}
          <FloorBar value={s.ratio * FLOOR_AT} mark={FLOOR_AT} colour={token['data-decode-model']} />
        {/if}
      {/snippet}
    </Tile>
    <div class="wide">
      <Tile label="Tokens per step" value={f.fixed(t?.tokens_per_step, 2)} sub={s.drafterText} />
    </div>
    <Tile
      label="All streams"
      value={f.tokPerSec(genShown.current)}
      sub="last 5 s · now {f.tokPerSec(t?.gen_tok_s)} · {s.running
        .length} of {s.slotCount} streams busy, {f.int(s.waiting)} waiting"
      short="{s.running.length} of {s.slotCount} busy"
      title="Tokens of all streams per second over the last 5 seconds, prompt reading included. Now: the last half second."
    />
    <Tile
      label="KV pool"
      value={f.percent(kvShare)}
      sub={kv ? `${f.int(kv.used_tokens)} of ${f.tokens(kv.pool_tokens)}` : null}
      short={kv ? f.tokens(kv.used_tokens) : null}
    >
      {#snippet bar()}
        <FloorBar value={kvShare ?? 0} mark={1} colour={token['data-kv-cache']} />
      {/snippet}
    </Tile>
    <Tile
      label="First token, p95"
      value={f.seconds(s.ttftP95)}
      sub={s.ttftP95 === null
        ? 'no finished request in 15 min'
        : `last 15 min${s.cacheShare === null ? '' : ` · ${f.percent(s.cacheShare)} of prompt from cache`}`}
      short="last 15 min"
      title={s.ttftP95 === null
        ? null
        : `p50 ${f.seconds(s.ttftP50)} · p95 queue wait ${f.seconds(s.queueP95)}, prompt reading ${f.seconds(s.readP95)}`}
    />
  </div>

  {#if breakdown}
    <section class="card pad">
      <div class="spread">
        <h2>Where the loop's time goes</h2>
        <span class="lbl">share of the step thread, last 15 minutes</span>
      </div>
      {#if loopParts.length > 0}
        <SplitBar segments={loopParts} format={(n) => f.percent(n, 1)} ariaLabel="Loop time" />
      {:else}
        <span class="sub">No ticks yet.</span>
      {/if}
      <span class="lbl num">
        First token p95 {f.seconds(s.ttftP95)}: queue wait {f.seconds(s.queueP95)}, prompt reading {f.seconds(
          s.readP95,
        )}
      </span>
    </section>
  {/if}

  <div class="charts">
    <ChartCard
      title="All streams, tok/s"
      columns={['Time', 'tok/s']}
      rows={minutes.map((p) => [f.clock(p.t_ms), f.int(p.gen_tok_s)])}
    >
      {#snippet legend()}<span class="lbl">last 15 minutes</span>{/snippet}
      <TimeChart
        x={times}
        series={rateSeries}
        range={window15}
        ariaLabel="All-streams throughput over the last 15 minutes, now {f.tokPerSec(t?.gen_tok_s)}"
        formatY={(n) => f.tokPerSec(n)}
        formatX={(n) => f.clock(n)}
      />
    </ChartCard>
    <ChartCard
      title="Decode step against its floor, ms"
      columns={['Time', 'Step p50', 'Floor']}
      rows={minutes.map((p) => [f.clock(p.t_ms), f.ms(p.step_ms_p50), f.ms(p.decode_floor_ms)])}
    >
      {#snippet legend()}
        <span class="legend lbl">
          <span><i class="sw line" style:background={token['data-decode-model']}></i>step p50</span>
          {#if floor !== null}
            <span><i class="sw line" style:background={token['data-other']}></i>floor</span>
          {/if}
          {#if band}<span><i class="sw" style:background={token['line-soft']}></i>{band.label}</span>{/if}
        </span>
      {/snippet}
      {#key floor === null}
        <TimeChart
          x={times}
          series={stepSeries}
          {band}
          range={window15}
          ariaLabel="Decode step time against its floor over the last 15 minutes, now {f.ms(t?.step_ms?.p50)}"
          formatY={(n) => f.ms(n)}
          formatX={(n) => f.clock(n)}
        />
      {/key}
    </ChartCard>
  </div>

  <div class="links">
    <a class="card go" href={href('power')}>
      <span>
        <span class="lbl">Power and cost today</span>
        <b class="num">
          {app.power
            ? `${f.watts(totalWatts(app.power.boards_w, app.power.host_w))} · ${f.kwh(app.power.energy_today_kwh)} · ${f.money(app.power.cost_today, app.power.currency)}`
            : f.DASH}
        </b>
      </span>
      <Icon name="chevron" />
    </a>
    <button
      type="button"
      class="card go"
      aria-expanded={showStreams}
      onclick={() => (showStreams = !showStreams)}
    >
      <span>
        <span class="lbl">Streams</span>
        <b class="num">{s.running.length} busy, {f.int(s.waiting)} waiting</b>
      </span>
      <Icon name="chevron" />
    </button>
  </div>

  <div class="lower">
    <section class={['card streams', showStreams && 'shown']}>
      <div class="spread inset">
        <h2>Streams</h2>
        <span class="lbl num">
          {s.running.length} busy · {f.int(s.waiting)} waiting{limit === null
            ? ''
            : ` · queue limit ${f.int(limit)}`}
        </span>
      </div>
      {#if s.running.length === 0}
        <p class="sub inset">No stream is running. Requests to {server.url ?? 'the server'} appear here.</p>
      {:else}
        <div class="scroll-x">
          <table class="t">
            <thead>
              <tr>
                <th>Slot</th>
                <th>Request</th>
                <th>State</th>
                <th>Context used</th>
                <th class="r">Per stream, tok/s</th>
                <th class="r">Tokens per step</th>
                {#if hasClients}<th>Client</th>{/if}
              </tr>
            </thead>
            <tbody>
              {#each s.running as x (x.slot)}
                <tr>
                  <td>{x.slot}</td>
                  <td class="mono req">{x.request_id ?? f.DASH}</td>
                  <td><span class={['badge', x.state]}>{stateText(x)}</span></td>
                  <td class="ctx">
                    <div>
                      <span class="track" aria-hidden="true">
                        <i style:width="{Math.max(1.5, Math.min(100, (x.tokens / x.context_tokens) * 100))}%"
                        ></i>
                      </span>
                      <span class="count">{f.int(x.tokens)}</span>
                    </div>
                  </td>
                  <td class="r">{f.int(x.tok_s)}</td>
                  <td class="r">{f.fixed(x.tokens_per_step, 1)}</td>
                  {#if hasClients}<td class="t-muted">{f.clientName(x.client)}</td>{/if}
                </tr>
              {/each}
            </tbody>
          </table>
        </div>
      {/if}
      <div class="lbl inset num">{f.plural(freeSlots, 'slot')} free</div>
    </section>
    <div class="side">
      <section class="card pad">
        <div class="spread">
          <h2>KV pool</h2>
          <span class="lbl num">
            {f.tokens(kv?.pool_tokens)}{s.setting('XEN_KV') ? ` · ${s.setting('XEN_KV')}` : ''}
          </span>
        </div>
        <SplitBar segments={kvParts} format={(n) => f.int(n)} ariaLabel="KV pool, tokens" />
        {#if s.cacheShare !== null}
          <span class="lbl">
            Prefix cache: {f.percent(s.cacheShare)} of prompt tokens in 15 min{s.stats?.prefix_cache
              ? `, ${f.plural(s.stats.prefix_cache.snapshots, 'snapshot')} in host RAM`
              : ''}.
          </span>
        {/if}
      </section>
      <section class="card pad">
        <div class="spread">
          <h2>Power and cost</h2>
          <a href={href('power')}>Open<span class="vh"> Power and cost</span></a>
        </div>
        {#if app.power}
          {@const p = app.power}
          <div class="figures num">
            <div><span class="lbl">Now</span><b>{f.watts(totalWatts(p.boards_w, p.host_w))}</b></div>
            <div><span class="lbl">Today</span><b>{f.kwh(p.energy_today_kwh)}</b></div>
            <div><span class="lbl">Cost</span><b>{f.money(p.cost_today, p.currency)}</b></div>
          </div>
          <span class="lbl num">
            {p.cost_projected === null
              ? 'not enough of today yet for a projection'
              : `${f.estimate(f.money(p.cost_projected, p.currency))} by midnight`}{p.method === 'tokens'
              ? ` at your token prices · electricity ${f.money(p.energy_cost_today, p.currency)}`
              : ''}{p.daily_budget === null ? '' : `, budget ${f.money(p.daily_budget, p.currency)}`} · {p.host_w ===
            null
              ? 'boards'
              : 'boards + host'}
          </span>
        {:else}
          <span class="sub">No power reading yet.</span>
        {/if}
      </section>
      <section class="card pad">
        <h2>Recent</h2>
        {#if app.activity.length > 0}<ActivityList limit={4} />{:else}<span class="sub">
            Nothing yet.
          </span>{/if}
      </section>
    </div>
  </div>
{/if}

<div class="phoneactions">
  <a class="btn" href={href('logs')}>Open logs</a>
  {#if server?.state === 'stopped'}
    <button
      type="button"
      class="btn primary"
      disabled={s.busy || !app.modelId}
      onclick={() => s.act(() => api.server.launch(app.modelId ?? ''))}
    >
      Launch
    </button>
  {:else}
    <button type="button" class="btn" disabled={s.busy || starting} onclick={() => (confirm = 'restart')}>
      Restart
    </button>
    {#if others.length > 0}
      <button type="button" class="btn" disabled={s.busy || starting || heldBy !== null} onclick={askSwitch}>
        Switch model
      </button>
    {/if}
  {/if}
</div>

{#if confirm === 'stop'}
  <Dialog title="Stop serving {app.modelId}?" onclose={() => (confirm = null)}>
    <p>
      {s.running.length > 0
        ? `${f.plural(s.running.length, 'reply', 'replies')} in flight will end with an error.`
        : 'No reply is in flight.'}
      Nothing restarts it until you launch again.
    </p>
    {#snippet actions()}
      <button type="button" class="btn" onclick={() => (confirm = null)}>Keep serving</button>
      <button
        type="button"
        class="btn danger"
        onclick={() => {
          confirm = null;
          void s.act(api.server.stop);
        }}
      >
        Stop
      </button>
    {/snippet}
  </Dialog>
{:else if confirm === 'restart'}
  <Dialog title="Restart {app.modelId}?" onclose={() => (confirm = null)}>
    <p>
      New requests are refused while {f.plural(s.running.length, 'running reply', 'running replies')}
      {s.running.length === 1 ? 'finishes' : 'finish'}, for at most 2 min. Then the server restarts with the
      saved settings{app.preset ? ` (${server?.preset?.label ?? ''})` : ''}.
    </p>
    {#snippet actions()}
      <button type="button" class="btn" onclick={() => (confirm = null)}>Cancel</button>
      <button
        type="button"
        class="btn primary"
        onclick={() => {
          confirm = null;
          void s.act(api.server.restart);
        }}
      >
        Restart
      </button>
    {/snippet}
  </Dialog>
{:else if confirm === 'switch'}
  <Dialog title="Switch to another model?" onclose={() => (confirm = null)}>
    <fieldset class="choices">
      <legend class="lbl">Serve next, with its saved settings</legend>
      {#each others as m (m.id)}
        <label>
          <input type="radio" name="switch-model" value={m.id} bind:group={target} />
          <span class="mono">{m.id}</span>
          <span class="lbl num">{f.fixed(m.size_gb, 1)} GB</span>
        </label>
      {/each}
    </fieldset>
    <p>
      New requests are refused while {f.plural(s.running.length, 'running reply', 'running replies')}
      {s.running.length === 1 ? 'finishes' : 'finish'}, for at most 2 min, and until the new model has loaded.
      If it does not start, {app.modelId} is launched again.
    </p>
    {#snippet actions()}
      <button type="button" class="btn" onclick={() => (confirm = null)}>Cancel</button>
      <button
        type="button"
        class="btn primary"
        disabled={target === null}
        onclick={() => {
          const id = target;
          confirm = null;
          if (id !== null) void s.act(() => api.server.switchTo(id));
        }}
      >
        Switch
      </button>
    {/snippet}
  </Dialog>
{/if}

<style>
  .tiles {
    display: grid;
    grid-template-columns: repeat(auto-fit, minmax(min(190px, 100%), 1fr));
    gap: 12px;
  }
  .wide {
    display: grid;
  }
  .charts {
    display: grid;
    grid-template-columns: repeat(auto-fit, minmax(min(420px, 100%), 1fr));
    gap: 12px;
  }
  .lower {
    display: flex;
    flex-wrap: wrap;
    gap: 12px;
    align-items: flex-start;
  }
  .streams {
    flex: 999 1 560px;
    padding: 8px 6px;
  }
  .inset {
    padding: 6px 10px 8px;
  }
  .side {
    flex: 1 1 300px;
    display: flex;
    flex-direction: column;
    gap: 12px;
    min-width: 0;
  }
  .req {
    font-size: 12.5px;
  }
  .ctx {
    min-width: 170px;
  }
  .ctx > div {
    display: flex;
    align-items: center;
    gap: 8px;
  }
  .track {
    flex: 1;
    height: 6px;
    border-radius: 3px;
    background: var(--line-soft);
    min-width: 60px;
  }
  .track i {
    display: block;
    height: 6px;
    border-radius: 3px;
    background: var(--data-kv-cache);
  }
  .count {
    min-width: 58px;
    text-align: right;
  }
  .badge.prefill {
    background: var(--data-weights-prompts-soft);
    color: var(--badge-text-weights-prompts);
  }
  .badge.parked,
  .badge.paused {
    background: var(--data-kv-cache-soft);
    color: var(--badge-text-kv-cache);
  }
  .figures {
    display: flex;
    flex-wrap: wrap;
    gap: 18px;
  }
  .figures div {
    display: flex;
    flex-direction: column;
  }
  .figures b {
    font-size: 20px;
  }
  .links {
    display: none;
    flex-direction: column;
    gap: 12px;
  }
  .go {
    font: inherit;
    text-align: left;
    display: flex;
    justify-content: space-between;
    align-items: center;
    padding: 12px 14px;
    min-height: 56px;
    text-decoration: none;
    color: var(--ink);
    cursor: pointer;
  }
  .go > span {
    display: flex;
    flex-direction: column;
  }
  .go b {
    font-size: 16px;
  }
  .choices {
    border: 0;
    margin: 0;
    padding: 0;
    display: flex;
    flex-direction: column;
    gap: 4px;
  }
  .choices label {
    display: flex;
    align-items: center;
    gap: 10px;
    min-height: 32px;
    cursor: pointer;
  }
  .choices .mono {
    font-size: 13px;
    overflow-wrap: anywhere;
  }
  .choices .num {
    margin-left: auto;
    white-space: nowrap;
  }
  .phoneactions {
    display: none;
    gap: 8px;
  }
  .phoneactions .btn {
    flex: 1;
    justify-content: center;
    min-height: 44px;
  }
  @media (max-width: 560px) {
    .phoneactions {
      display: flex;
    }
    .tiles :global(.bar) {
      display: none;
    }
    .tiles {
      grid-template-columns: repeat(2, minmax(0, 1fr));
      gap: 10px;
    }
    .wide,
    .side,
    .charts {
      display: none;
    }
    .links {
      display: flex;
    }
    .streams {
      display: none;
    }
    .streams.shown {
      display: block;
    }
  }
</style>
