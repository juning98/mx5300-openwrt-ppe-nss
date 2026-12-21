'use strict';
'require view';
'require rpc';
'require poll';

const readStatus = rpc.declare({ object: 'mx5300', method: 'status', reject: true });
const readTable = rpc.declare({ object: 'mx5300', method: 'table', reject: true });
// Use the same method and permission as LuCI network.js. A session with
// network status access need not have direct access to netifd configuration.
const wireless = rpc.declare({ object: 'luci-rpc', method: 'getWirelessDevices' });
const fmt = n => n == null ? '—' : Number(n).toLocaleString('zh-CN');
const validName = n => typeof n === 'string' && /^[\w.:-]+$/.test(n);
async function radioStatus() {
	const unavailable = error => ({ list: [], error });
	try {
		const data = await wireless();
		if (data === 6) return unavailable('当前会话没有无线状态读取权限');
		if (typeof data === 'number') return unavailable('无线 RPC 返回状态码 '+data);
		if (!data || typeof data !== 'object' || Array.isArray(data))
			return unavailable('无线 RPC 返回格式异常');
		const list = [];
		for (const id of Object.keys(data).sort()) {
			const r = data[id];
			if (!validName(id) || !r || typeof r !== 'object' ||
			    (r.interfaces != null && !Array.isArray(r.interfaces)) ||
			    (r.up == null && r.disabled == null && !r.interfaces && !r.config))
				return unavailable('无线 RPC 返回格式异常');
			const names = (r.interfaces || []).map(x => x?.ifname).filter(validName);
			const cfg = r.config || {}, freq = r.iwinfo?.frequency;
			const band = ({'2g':'2.4 GHz','5g':'5 GHz'})[cfg.band] ||
				(freq >= 2400 && freq < 2500 ? '2.4 GHz' : freq >= 4900 && freq < 5900 ? '5 GHz' : '—');
			const ch=r.iwinfo?.channel ?? r.interfaces?.find(x=>x?.iwinfo?.channel)?.iwinfo.channel;
			list.push({id, names, band, up:r.up, pending:r.pending, disabled:r.disabled,
				channel:Number.isInteger(ch) && ch>0 && ch<=196 ? ch : null,
				pci:/pci/.test(cfg.path || ''), soc:/wifi@|[.]wifi/.test(cfg.path || '')});
		}
		return list.length ? { list } : unavailable('无线服务未返回射频');
	} catch (e) {
		return unavailable(/-32002|access denied|permission denied/i.test(e?.message || '') ?
			'当前会话没有无线状态读取权限' : '无线 RPC 调用失败');
	}
}
function size(n) {
	if (n == null) return '—';
	let u = 0;
	while (n >= 1024 && u < 4) { n /= 1024; u++; }
	return n.toFixed(u ? 2 : 0) + [' B',' KiB',' MiB',' GiB',' TiB'][u];
}
function grid(labels, rows) {
	return E('div', { class: 'mxScroll' }, E('table', { class: 'table' }, [
		E('thead', {}, E('tr', { class: 'tr' }, labels.map(x => E('th', { class: 'th' }, x)))),
		E('tbody', {}, rows.map(r => E('tr', { class: 'tr' }, r.map(x => E('td', { class: 'td' }, x)))))
	]));
}
function card(title, value, note) {
	return E('div', { class: 'mxBox' }, [ E('small', {}, title), E('strong', {}, value), E('small', {}, note) ]);
}
const note = str => E('p', { class: 'mxNote' }, str);
function meter(pct) {
	return E('div', { class: 'mxBar' }, E('i', { style: 'width:' + Math.min(100, Math.max(0,pct)) + '%' }));
}
function radioRows(radios, ports, path, active) {
	const matched = new Set();
	const rows = [];
	function add(id, r, names, dev) {
		const d = dev?.driver || '';
		const pci = d ? d.startsWith('ath10k') : r.pci;
		const soc = d ? d.startsWith('ath11k') : r.soc;
		let state = '待确认';
		if (r.disabled) state = '已禁用';
		else if (r.pending) state = '启动中';
		else if (r.up === false) state = '未就绪';
		else if (r.up && !names.length) state = '已启用，未报告运行接口';
		else if (r.up && !dev) state = '接口未在系统中确认';
		else if (r.up && pci) state = '主机转发 · 不支持 NSS';
		else if (r.up && soc && dev) state = path + (active ? ' · 共享路径' : '');
		else if (!id) state = '仅发现接口，射频状态待确认';
		rows.push([[id,dev?.phy].filter(Boolean).join(' / '), pci ? 'QCA9984' : soc ? 'IPQ8074' : '未识别',
			r.band || '—', r.up && !r.disabled && dev ? fmt(r.channel) : '—',
			d || '—', names.join(', ') || '—', state]);
	}
	for (const r of radios.list) {
		const dev = ports.find(o => o.phy && r.names.includes(o.name));
		r.names.forEach(name => matched.add(name));
		add(r.id,r,r.names,dev);
	}
	for (const o of ports)
		if (o.phy && !matched.has(o.name)) add('',{},[o.name],o);
	return rows;
}
const usable = n => Number.isSafeInteger(n) && n>=0;
const changed = (a,b) => usable(a) && usable(b) && a>=b ? a-b : null;
const continuous = (s,p) => !!p && usable(s.sampleMs) && usable(p.sampleMs) &&
	s.sampleMs>p.sampleMs && s.sampleMs-p.sampleMs<=14500;

// The MAC size and broadcast bins overlap. Match the observed five-frame
// cadence only if a single phase fits the entire window. Never subtract it.
function wanWindow() {
	let history=[];
	return (s,old)=>{
		const read=x=>{
			const w=x?.ports?.find(o=>o.name==='wan'), p=x?.ppe;
			if (!w || !p) return null;
			return {raw:w.rx_dropped, pre:w.rx_dropped_pre, bc:w.rx_broadcast, size:w.rx_64byte,
				err:w.rx_errors, mac:w.rx_mac_errors, prx:p.wanPrxDrops, bm:p.wanBmDrops, fc:p.wanBmFcDrops};
		};
		const now=read(s), before=read(old), keys=['raw','bc','size','err','mac','prx','bm','fc'];
		const dt=continuous(s,old) ? s.sampleMs-old.sampleMs : null;
		const delta=Object.fromEntries(keys.map(k=>[k,dt ? changed(now?.[k],before?.[k]) : null]));
		const stop=msg=>{history=[];return {now,delta,msg};};
		if (!now) return stop('当前未发现 wan 接口。');
		if (!dt || !before) return stop('等待连续采样。重启、超时或采样中断后重新计时。');
		if (['err','mac','prx','bm','fc'].some(k=>delta[k]>0))
			return stop('接收错误或硬件丢弃增加，请检查端口、PPE 和缓冲区。');
		if (keys.some(k=>delta[k]===null) || !usable(before.pre) || !usable(now.pre))
			return stop('计数不完整或出现回退，暂停判断。');
		if (before.pre!==before.raw || now.pre!==now.raw)
			return stop('读取 MAC 统计期间丢弃计数变化，跳过这个区间。');
		if (delta.raw%5 || delta.bc<delta.raw || delta.size<delta.raw)
			return stop('本次丢弃不符合已测广播特征，请另查原因。');
		history.push({ms:dt,n:delta.raw});
		if (history.length>5) history.shift();
		let ms=0,n=0,lo=0,hi=5000;
		for (const x of history) {
			ms+=x.ms; n+=x.n;
			lo=Math.max(lo,n*1000-ms-150);
			hi=Math.min(hi,(n+5)*1000-ms+150);
		}
		if (lo>=hi) return stop(delta.raw ? '丢弃节奏与已测广播不符，请另查原因。' : '本次没有新增 RX 丢弃。');
		if (history.length<3 || ms<15000 || n<15)
			return {now,delta,msg:delta.raw ? '正在核对多次采样的丢弃与广播变化。' : '本次没有新增 RX 丢弃。'};
		return {now,delta,msg:'近 '+(ms/1000).toFixed(1)+' 秒增加 '+fmt(n)+
			'，与每 5 秒 5 帧的短广播节奏相符。计数无法确认协议或逐帧归因。'};
	};
}
function wanRows(result) {
	if (!result?.now) return [note(result?.msg || 'WAN 未返回数据。')];
	const fields=['raw','bc','size','err','mac','prx','bm','fc'];
	return [grid(['WAN','RX 丢弃','广播','64 字节帧','RX 错误','MAC 错误','PPE PRX','BM 丢弃','BM 流控丢弃'],
		[['当前',...fields.map(k=>fmt(result.now[k]))],['本次增加',...fields.map(k=>fmt(result.delta[k]))]]),
		note(result.msg),note('保留 Linux 原始丢弃计数。广播和短帧有重叠，端口 5 的硬件计数单独对照，各列不相加。')];
}
// Activation means the budget, both radios, queue and START all agree.
// A requested module parameter or an up NSS core cannot establish this.
function profileState(p) {
	const b=p.budget;
	const live=p.core?.running===1;
	if (!live) return '核心未运行或状态未知';
	if (!p.target) return '当前固件不匹配';
	if (p.blocked) return '启动回执异常，已停止重试';
	if (p.start_rc===-61) return '等待无线启动';
	if (p.start_rc!==0) return '无线启动失败';
	if (p.fallback) return p.tx===8192 ? '已回退至 8,192' : '按自定义参数运行';
	if (!p.active) return '通用资源配置';
	const ranges=p.ranges;
	const radios=ranges?.length===2 && [0,1].every(id=>{
		const r=ranges.find(x=>x.radio===id);
		const depth=id===p.band2 ? 16384 : 32768;
		return r && r.fc0===depth && r.fc1===depth && r.fc2===depth && r.fc3===32768;
	});
	if (p.tx!==32768 || p.wifi!==40960 || p.radio_ack!==3 || p.main!==32 || p.additional!==33 ||
	    p.ext_start!==22 || ![0,1].includes(p.band2) || !radios || b?.get_rc!==0 ||
	    b.read_high!==67392 || b.read_low!==4352 || b.pbuf_bytes!==9000000 ||
	    b.pbuf_rc!==0 || b.acked!==2198 || b.prepare_rc!==0 || ![0,-110].includes(b.set_rc))
		return '资源确认不完整';
	if (p.queue_rc!==0) return '无线已启动，队列未确认';
	return '原厂资源参数已启用';
}
function resourceRows(n) {
	const p=n.profile;
	if (!p) return [];
	const b=p.budget,post=n.internalStats?.post,rx=p.status,pl=p.payload;
	const reason=['','射频组合不匹配或已指定自定义参数','启动时可用内存不足','未能预留全部描述符内存',
		'额外缓冲页未全部确认','共享池水位未确认','扩大借用索引表失败'];
	const out=[E('h3',{},'MX5300 · 216960-R2 资源状态'),
		E('div',{class:'mxGrid'},[
			card('NSS 无线卸载',profileState(p),'启动返回值 '+fmt(p.start_rc)+'　射频确认 '+fmt(p.radio_ack)),
			card('每池普通 / 扩展描述符',p.tx ? fmt(p.tx)+' / '+fmt(p.tx) : '—',
				'地址表 '+fmt(p.main)+' + '+fmt(p.additional)+' 段，扩展起始段 '+fmt(p.ext_start)),
			card('Wi-Fi 配额',p.wifi ? fmt(p.wifi) : '—',p.queue_rc===0?'N2H 队列上限 256 已确认':'队列设置返回值 '+fmt(p.queue_rc)),
			card('系统当前可用内存',p.availableKiB!=null?size(p.availableKiB*1024):'—',
				b?.avail_kib?'分配前 '+size(b.avail_kib*1024)+'，门槛 '+size(b.min_kib*1024):'启动样本不可用')
		])];
	if (p.fallback) out.push(note('回退原因 '+fmt(p.fallback)+'　'+(reason[p.fallback]||'请核对启动日志')+'。'));
	if (b) out.push(grid(['共享池目标低 / 高','启动前回读低 / 高','启动后回读低 / 高','额外缓冲请求','已确认页数'],
		[[fmt(b.low)+' / '+fmt(b.high),b.get_rc===0?fmt(b.read_low)+' / '+fmt(b.read_high):'—',
		  post?.attempted===1 && post.rc===0?fmt(post.low)+' / '+fmt(post.high):'—',
		  fmt(b.pbuf_bytes)+' B',fmt(b.acked)]]));
	if (p.ranges?.length && p.radio_ack) {
		const rows=p.ranges.filter(r=>p.radio_ack & (1<<r.radio)).map(r=>[
			'pdev '+fmt(r.radio),p.active?(r.radio===p.band2?'2.4 GHz':'5 GHz'):'—',
			...[r.fc0,r.fc1,r.fc2,r.fc3].map(fmt)]);
		out.push(grid(['内部射频','频段','范围 0','范围 1','范围 2','范围 3'],rows));
		if (p.active) out.push(note((p.detected?'按启动时指定的频段编号配置。':'启动时未识别频段，使用 MX5300 默认顺序。')+
			'每路按终端数量选一个范围。独立的 ath10k 不占这两个发送池。'));
	}
	if (rx) out.push(note('接收缓冲 '+fmt(rx.room)+' B，状态报文超长 '+fmt(rx.oversize)+'，短头 '+fmt(rx.short)+'。'));
	if (pl && p.n2h?.last_valid && p.core?.supported) {
		const age=changed(p.core.ms,pl.ms);
		out.push(grid(['最近有效样本距今','载荷空闲 / 总量','最低空闲','申请失败累计','队列丢弃','最长报告间隔'],[[
			age==null?'—':fmt(age)+' ms',fmt(pl.free)+' / '+fmt(pl.total),fmt(pl.min),
			fmt(pl.fail),fmt(pl.queue_drop),fmt(pl.gap_max)+' ms']]));
		if (p.refill) out.push(note('主机补充失败　分配 '+fmt(p.refill.skb)+'　DMA 映射 '+fmt(p.refill.dma)+'　索引槽 '+fmt(p.refill.slot)+
			'。N2H 的载荷和 DDR 失败可能重复计数。'));
	}
	return out;
}
function wideVdev(n) {
	const p=n.profile;
	if (!p?.vdevs?.length || !p.core?.running || !p.core?.supported) return null;
	return p.vdevs.map(v=>({ifnum:v.ifn,generation:v.generation,reports:v.reports,txRcvd:v.rcvd,
		txEnqueue:v.enqueue,txEnqueueFail:v.enq_fail,descFail:v.desc_fail,ringFull:v.hw_full,dropped:v.dropped,
		gap:v.gap_max,ms:v.ms}));
}
function ruleState(s,old) {
	const n=s.nss,p=old?.nss;
	const diff=k=>continuous(s,old)?changed(n[k],p?.[k]):null;
	const route=diff('flowFirmwareReject'),bridge=diff('bridgeFirmwareReject');
	const a=n.createAlloc;
	const items=[grid(['创建规则失败','路由累计','桥接累计','本次路由','本次桥接'],
		[['驱动 firmware 类别',fmt(n.flowFirmwareReject),fmt(n.bridgeFirmwareReject),fmt(route),fmt(bridge)]])];
	if (route>0 || bridge>0)
		items.push(note('本次有规则未安装。请核对同一时间的日志，软件路径仍可转发。'));
	else if (route===0 && bridge===0) items.push(note('本次未新增规则拒绝。'));
	if (a) items.push(note('明确返回 error 4 的首次建规则请求　路由 '+fmt(a.route)+' / 桥接 '+fmt(a.bridge)+
		'。有限重试'+(a.enabled?'已启用':'已关闭')+'，已重试 '+fmt(a.retried)+' 次，恢复 '+fmt(a.recovered)+' 次。'));
	else if (n.recentFirmware>0)
		items.push(note('最近保留的 '+fmt(n.recentFirmware)+' 条路由 firmware 拒绝记录中，detail 4 有 '+
			fmt(n.recentDetail4)+' 条。记录会轮替，详情码也可能来自传输层。'));
	items.push(note('firmware 类别含多种失败。固件明确拒绝 IPv4 / IPv6 建规则且返回 error 4 时，共享缓冲或连接方向记录可能分配失败。'));
	const active=n.profile?.rules?.filter(x=>x.initial>0);
	if (active?.length) {
		items.push(grid(['规则路径','首次 error 4','恢复','最近拒绝前的空闲 / 总量','样本与拒绝间隔'],active.map(x=>{
			const snap=n.profile.atRule?.find(y=>y.ip===x.ip && y.bridge===x.bridge && y.sample===x.sample);
			return ['IPv'+fmt(x.ip)+(x.bridge?' 桥接':' 路由'),fmt(x.initial),fmt(x.recovered),
				snap?fmt(snap.free)+' / '+fmt(snap.total):'—',snap?fmt(snap.age_ms)+' ms':'—'];
		})));
		items.push(note('表中的空闲量取自最近一次有效报告，无法还原拒绝瞬间的水位。'));
	}
	return items;
}
function wifiCounters(s, old) {
	const n=s.nss, prev=old?.nss;
	const why={missing:'未找到 wifili_rx',denied:'无法读取 wifili_rx，权限不足',invalid:'wifili_rx 格式异常或数据不完整',
		io:'wifili_rx 读取出错',empty:'wifili_rx 未返回统计'};
	const result=[];
	const h=n.internalStats;
	if (h) {
		result.push(note('内部无线统计请求'+(h.requested?'返回 rc '+fmt(h.rc)+'，响应 '+fmt(h.response)+'，错误 '+fmt(h.error):'未发出')+
			'。SoC 短消息 '+fmt(h.short)+'，最近长度 '+fmt(h.lastLen)+' 字节。'));
		if (h.txPools?.length===4) result.push(grid(['最近一次 SoC 快照','在用','空链失败','触及限额','扩展在用','扩展失败'],
			h.txPools.map(x=>[x.id,x.used,x.fail,x.limitDrop,x.extUsed,x.extFail].map(fmt))));
		if (h.totals?.length===4 && h.soc?.valid) {
			const prior=prev?.internalStats;
			const same=continuous(s,old) && prior?.soc?.generation===h.soc.generation &&
				n.profile?.core?.epoch===prev?.profile?.core?.epoch && h.soc.valid>prior.soc.valid;
			result.push(grid(['发送池','在用峰值','空链失败累计','Δ 空链失败','触及限额累计','Δ 触及限额','扩展峰值','扩展失败累计'],
				h.totals.map(t=>{
					const before=prior?.totals?.find(x=>x.id===t.id);
					const inc=k=>same && before ? changed(t[k],before[k]) : null;
					return [t.id,t.peak,t.fail,inc('fail'),t.limit,inc('limit'),t.ext_peak,t.ext_fail].map(fmt);
				})));
			result.push(note('峰值取自收到的报告，可能漏掉瞬时峰值。自本轮无线初始化起有效报告 '+fmt(h.soc.valid)+
				'，完整报告 '+fmt(h.soc.full)+'，最长间隔 '+fmt(h.soc.gap_max_ms)+' ms。'));
		}
	} else if (n.statsPush!=null) result.push(note('统计请求参数'+(n.statsPush?'已开启':'已关闭')+'。当前驱动未提供启动回执。'));
	const wide=wideVdev(n), priorWide=prev && wideVdev(prev);
	const vdevs=wide || n.vdevs, before=priorWide || prev?.vdevs;
	if (!n.wifiState) result.push(note('旧版采集程序仅提供 SoC 报告和 VDEV 汇总，分接口统计待更新。'));
	else if (n.wifiState !== 'ok') result.push(note(why[n.wifiState] || '无线统计不可用'));
	else if (!vdevs?.length) result.push(note('尚未见 VDEV 报告，相关计数留空。'));
	else {
		if (n.splitVdev) result.push(note('驱动返回重复的接口号，保留各行并暂停差值计算。'));
		const rows=vdevs.map(v=>{
			const p=before?.find(x=>x.ifnum===v.ifnum);
			const valid=p && !!wide===!!priorWide && v.generation===p.generation &&
				n.profile?.core?.epoch===prev?.profile?.core?.epoch && !n.splitVdev && !prev.splitVdev && continuous(s,old) &&
				['reports','txRcvd','txEnqueue','txEnqueueFail','descFail','ringFull','dropped']
					.every(k=>changed(v[k],p[k])!==null);
			const delta=k=>valid ? fmt(v[k]-p[k]) : '—';
			let state='等待连续采样';
			if (valid) {
				if (v.reports===p.reports) state='未收到新报告';
				else if (v.dropped>p.dropped || v.txEnqueueFail>p.txEnqueueFail || v.ringFull>p.ringFull)
					state='入队失败、环满或丢弃增加';
				else if (v.descFail>p.descFail) state='分配失败增加，入队失败和丢弃未增';
				else state='本次未新增失败';
			}
			return [fmt(v.ifnum),state,delta('reports'),delta('txRcvd'),delta('txEnqueue'),delta('txEnqueueFail'),
				delta('descFail'),delta('ringFull'),delta('dropped')];
		});
		result.push(grid(['NSS 接口','本次变化','Δ 报告','Δ TX 收到','Δ TX 入队','Δ 入队失败','Δ 分配失败','Δ 环满','Δ 丢弃'],rows));
		result.push(grid(['NSS 接口','VDEV 报告','TX 收到','TX 入队','入队失败','描述符分配失败','环满','VDEV 丢弃'],
			vdevs.map(v=>[v.ifnum,v.reports,v.txRcvd,v.txEnqueue,v.txEnqueueFail,v.descFail,v.ringFull,v.dropped].map(fmt))));
		if (wide) result.push(note('VDEV 使用 64 位累计。最长报告间隔　'+wide.map(x=>'接口 '+fmt(x.ifnum)+' 为 '+fmt(x.gap)+' ms').join('，')+'。'));
		result.push(note('Δ 为同一接口相邻两次采样的变化。首次出现、计数回退或重启时留空。NSS 接口号与 radio、phy 编号无固定对应关系。'));
	}
	return result;
}
function overview(s, radios, old, dt, wan) {
	const p = s.ppe, n = s.nss, ports = s.ports;
	const wide=wideVdev(n);
	const latest=k=>wide ? wide.reduce((v,x)=>v+x[k],0) : n[k];
	const cores = s.cores.map((x,i) => 'NSS' + i + ' ' + (x === 1 ? '运行' : x === 0 ? '停止' : '未知'));
	const active = n.running > 0 && s.ath11k === 1;
	const path = active ? '已选择 NSS' : s.ath11k === 0 ? '主机路径' : '待确认';
	const cpu = s.cpu.map(([id,total,idle]) => {
		const prev = old?.cpu.find(row => row[0] === id);
		const delta = prev ? total-prev[1] : 0;
		const pct = delta > 0 ? Math.max(0,Math.min(100,100*(1-(idle-prev[2])/delta))) : null;
		return E('div', { class: 'mxBox' }, [ E('small', {}, 'CPU ' + id),
			E('strong', {}, pct == null ? '采样中' : pct.toFixed(1) + '%'), meter(pct || 0) ]);
	});
	const ct = [4,6].map(v => {
		const c = s['ct'+v];
		return ['IPv'+v, fmt(c?.hw), fmt(c?.sw), fmt(c?.candidate), fmt(c?.other)];
	});
	const wifi = radioRows(radios,ports,path,active);
	const net = ports.map(o => {
		const prev = old?.ports.find(x => x.name === o.name);
		const rate = key => {
			const diff = o[key] - prev?.[key];
			return diff >= 0 && dt > 0 ? (diff*8/dt/1e6).toFixed(2) : '—';
		};
		return [o.name, rate('rx_bytes'), rate('tx_bytes'), size(o.rx_bytes), size(o.tx_bytes),
			fmt(o.rx_errors)+' / '+fmt(o.tx_errors), fmt(o.rx_dropped)+' / '+fmt(o.tx_dropped)];
	});
	return [
		E('div', { class: 'mxGrid' }, [
			card('fw4 · 运行流表', ({hardware:'请求硬件分载',software:'仅软件分载',off:'未启用'})[s.fw4] || '无数据', '实际命中请查流表与计数'),
			card('PPE · 当前驱动记录', fmt(p.live_entries), p.offloaded == null ? '驱动统计不可用' : '累计下发 '+fmt(p.offloaded)),
			card('NSS · 内核状态', cores.join(' / ') || '无数据', 'ath11k '+path),
			card('NSS · 已安装路由规则', n.v4 == null ? '—' : fmt(n.v4 + n.v6), 'IPv4 '+fmt(n.v4)+'　IPv6 '+fmt(n.v6)),
			card('NSS · 已安装桥接规则', fmt(n.bridged), 'Wi-Fi 报告次数　SoC '+fmt(n.socReports ?? n.reports)+' / VDEV '+fmt(n.vdevReports))
		]),
		s.pending ? note('检测到 /etc/nss-wifi.pending。NSS 正在启动保护期内或上次启动失败，请检查 logread -e nss-wifi。') : '',
		...resourceRows(n),
		E('h3', {}, '连接跟踪'),
		grid(['协议','硬件分载','仅软件分载','普通转发候选','其他未分载'],ct),
		note('来源 '+s.ctSource+'。优先统计 HW_OFFLOAD，随后为 OFFLOAD。普通转发候选限已双向通信且原向、回向的源地址均非本机的未分载连接，含可能的桥接流量。仅有 proc 时，所有未分载项并入最后一列。'),
		E('h3', {}, '无线射频'),
		radios.error ? note(radios.error+'。仅列出采集程序能识别的无线接口。') : '',
		wifi.length ? grid(['设备','芯片','频段','信道','驱动','接口','数据路径'],wifi) : note('当前没有可显示的射频或无线接口。'),
		note('按运行接口、总线和驱动匹配，禁用时芯片按设备路径推断。两路 ath11k 共享 NSS，单台终端是否命中请单独测速并检查下方计数增量。'),
		E('h3', {}, '处理器负载'),
		E('div', { class: 'mxGrid' }, cpu),
		E('h3', {}, '接口流量'),
		grid(['接口','接收 Mb/s','发送 Mb/s','总接收','总发送','错误 RX / TX','丢弃 RX / TX'],net),
		note('接口计数有重叠，硬件旁路流量也可能不计入主机接口。负载和速率从第二次采样起显示。'),
		E('h3', {}, 'WAN 接收丢弃'),
		...wanRows(wan),
		E('h3', {}, 'PPE 分载与异常'),
		grid(['重新下发','流表已满','硬件操作失败','发送丢弃','主机队列拒绝','交由 NSS'],
			[[p.reinstalled,p.table_full,p.hardware_op_failed,p.xmit_drop,p.port_host_qdisc,p.nss_firmware_flow].map(fmt)]),
		E('h3', {}, 'NSS 转发与异常'),
		grid(['节点','接收包','发送包','丢弃','异常事件'],[4,6].map(v => {
			const x=n['node'+v];
			return ['IPv'+v,fmt(x?.rx),fmt(x?.tx),fmt(x?.drop),fmt(x?.exceptions)];
		})),
		grid(['当前规则 RX 包','当前规则 TX 包','桥接活跃','描述符分配失败','发送环满','VDEV 丢弃'],
			[[n.rx,n.tx,n.bridgeActive,latest('descFail'),latest('ringFull'),latest('dropped')].map(fmt)]),
		note('当前规则的包数随规则老化下降。节点异常包含交回 CPU 的事件。描述符分配失败按次数累计，同一帧可能多次尝试，不能据此推算丢包率。'),
		...ruleState(s,old),
		E('h3', {}, 'NSS 无线接口统计'),
		...wifiCounters(s,old)
	];
}

return view.extend({
	load() {
		return Promise.all([readStatus(), radioStatus()]);
	},
	render(initial) {
		const main=E('div'), table=E('div'), stamp=E('small');
		let previous;
		const wan=wanWindow();
		function refresh(data) {
			const prior=continuous(data[0],previous) ? previous : undefined;
			const dt=prior ? (data[0].sampleMs-prior.sampleMs)/1000 : NaN;
			main.replaceChildren(...overview(data[0], data[1], prior, dt, wan(data[0],prior)));
			previous=data[0];
			stamp.textContent='最近采样 '+new Date().toLocaleTimeString()+'　— 表示无数据';
		}
		const button=E('button', { type:'button', class:'btn cbi-button cbi-button-action',
			click: async function() {
				button.disabled=true;
				try {
					const t=(await readTable()).table;
					if (!t) throw new Error();
					const ratio=t.slots/t.capacity*100;
					table.replaceChildren(
						E('p',{},'硬件槽位 '+fmt(t.slots)+' / '+fmt(t.capacity)+'　'+ratio.toFixed(2)+'%　'+new Date().toLocaleTimeString()),
						meter(ratio), grid(['IPv4 表项','IPv6 表项','非零包计数表项','包数','字节数'],
							[[fmt(t.v4),fmt(t.v6),fmt(t.hits),fmt(t.packets),fmt(t.bytes)]]));
				} catch (e) { table.replaceChildren(note('无法读取 PPE 硬件表，请检查 debugfs 和驱动。')); }
				finally { button.disabled=false; }
			}
		},'读取硬件流表');
		refresh(initial);
		const auto=E('input',{type:'checkbox'});
		const update=async () => {
			if (once.disabled || button.disabled) return;
			once.disabled=button.disabled=true;
			try { refresh(await this.load()); }
			catch (e) {
				previous=undefined;
				stamp.textContent='采样失败，下方保留上次读数';
			} finally { once.disabled=button.disabled=false; }
		};
		const once=E('button',{type:'button',class:'btn cbi-button cbi-button-action',click:update},'刷新状态');
		const tick=() => {
			if (!auto.isConnected || !auto.checked) {
				poll.remove(tick);
				return;
			}
			if (!document.hidden) return update();
		};
		auto.addEventListener('change',() => {
			if (auto.checked) poll.add(tick,8);
			else poll.remove(tick);
		});
		return E('div',{class:'mxPane'},[
			E('style',{},'.mxPane .mxGrid{display:grid;grid-template-columns:repeat(auto-fit,minmax(150px,1fr));gap:12px;margin:12px 0}.mxPane .mxBox{border:1px solid #8196ae55;border-radius:8px;padding:14px}.mxPane .mxBox strong{display:block;font-weight:600;font-size:1.25em;line-height:1.6;margin:5px 0}.mxPane small,.mxPane .mxNote{opacity:.8;font-size:.91em;line-height:1.6}.mxPane h3{margin-top:1.5em}.mxPane .mxScroll{overflow-x:auto;margin:8px 0}.mxPane .mxScroll table{width:100%;margin:0;white-space:nowrap;font-variant-numeric:tabular-nums}.mxPane .mxBar{height:6px;background:#8498ae44;overflow:hidden;border-radius:3px;margin:8px 0}.mxPane .mxBar i{display:block;height:100%;background:#0d9488}.mxPane .mxNote{margin:9px 0 16px}'),
			E('h2',{},'硬件加速'),
			E('div',{},[once, E('label',{},['　', auto, ' 本页可见时每 8 秒刷新　']),stamp]),
			note('打开页面时读取一次。连续采样可查看区间速率，切到后台即暂停。硬件流表需单独读取。'),
			E('h3',{},'PPE 硬件流表'),button,table,
			note('按需读取当前硬件表。表项按方向记录，IPv4 占 1 个槽位，IPv6 占 2 个。不同引擎的规则与下方连接数不可相加。'),
			main
		]);
	},
	handleSaveApply: null, handleSave: null, handleReset: null
});
