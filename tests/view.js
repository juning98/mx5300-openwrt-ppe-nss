// Node smoke test for LuCI functions and the on-demand update, with a minimal DOM.
const fs = require('node:fs'), assert = require('node:assert/strict');
const code = fs.readFileSync('files/www/luci-static/resources/view/status/mx5300.js','utf8');
const radios = {
	radio1: { up: true, config:{band:'2g',path:'platform/soc/c000000.wifi+1'},interfaces:[{ifname:'phy2-ap0'}] },
	radio0: { up: true, config:{band:'5g',path:'pci0000:00/0000:01:00.0'},interfaces:[{ifname:'phy0-ap0'}] },
	radio2: { up: true, config:{band:'5g',path:'platform/soc/c000000.wifi'},interfaces:[{ifname:'phy1-ap0'}] }
};
const status={ cpu:[[0,100,70]], ports:[
	{name:'phy0-ap0',driver:'ath10k_pci',phy:'phy0'},
	{name:'phy1-ap0',driver:'ath11k',phy:'phy1'},
	{name:'phy2-ap0',driver:'ath11k',phy:'phy2'}],
	cores:[1], ath11k:1, nss:{running:1,reports:10}, ppe:{offloaded:15,live_entries:7},
	ct4:{hw:3,sw:6,candidate:4,other:1},ct6:null,ctSource:'netlink',fw4:'hardware' };
let poller,button,auto,once,radioReply=radios,statusCalls=0,tableCalls=0,failStatus=false;
const document={hidden:false};
const E=(tag,attrs={},children)=> {
    const el={tag,attrs,children:[children],isConnected:true,
        replaceChildren(...c){this.children=c;},addEventListener(event,f){this[event]=f;}};
    if(tag==='button' && children==='读取硬件流表') button=el;
    if(tag==='button' && children==='刷新状态') once=el;
    if(tag==='input') auto=el;
    return el;
};
const view = new Function('view','rpc','poll','E','document',code)(
	{extend:o=>o},{declare:({object,method})=>{
		assert.ok(['mx5300.status','mx5300.table','luci-rpc.getWirelessDevices'].includes(object+'.'+method));
		return async()=>{
            if (method==='table') { tableCalls++;return {table:{v4:2,v6:1,slots:4,capacity:4096}}; }
            if (method==='status') { statusCalls++;if(failStatus)throw Error('mock timeout');return structuredClone(status); }
			if (radioReply instanceof Error) throw radioReply;
			return radioReply;
		};
	}},
    {add(f,interval){assert.equal(interval,8);assert.ok(!poller);poller=f;},
     remove(f){assert.equal(f,poller);poller=null;}},E,document);
(async()=>{
    const tree=view.render(await view.load());
    assert.equal(statusCalls,1);assert.equal(tableCalls,0);
    assert.ok(!poller && !auto.checked);
    await Promise.all([once.attrs.click(),once.attrs.click()]);
    assert.equal(statusCalls,2);
    auto.checked=true;auto.change();
    document.hidden=true;await poller();assert.equal(statusCalls,2);
    document.hidden=false;await Promise.all([poller(),poller()]);
    assert.equal(statusCalls,3);assert.equal(tableCalls,0);
	const line=()=>JSON.stringify(tree);
	assert.match(line(),/QCA9984/);
	assert.equal(line().match(/已选择 NSS · 共享路径/g).length,2);
	assert.match(line(),/不支持 NSS/);
	assert.match(line(),/请求硬件分载/);
	assert.match(line(),/旧版采集程序/);
	assert.match(line(),/SoC 10 \/ VDEV —/);
	radios.radio0.interfaces=[];
	radios.radio2.iwinfo={channel:36};
	status.ports=status.ports.filter(x=>x.phy!=='phy0');
	await poller();
	assert.match(line(),/已启用，未报告运行接口/);
	assert.doesNotMatch(line(),/主机转发 · 不支持 NSS/);
	assert.match(line(),/信道/);
	assert.match(line(),/"36"/);
	radios.radio0.interfaces=[{ifname:'phy0-ap0'}];
	await poller();
	assert.match(line(),/接口未在系统中确认/);
	radios.radio0.up=false;radios.radio0.disabled=true;
	radios.radio1.interfaces[0].config={key:'NEVER_LOG'};
	assert.doesNotMatch(JSON.stringify((await view.load())[1]),/NEVER_LOG/);
	status.sampleMs=1000;
	const v={ifnum:30,reports:97,txRcvd:61,txEnqueue:60,txEnqueueFail:1,ringFull:0,descFail:12922872,dropped:0};
	status.nss={running:1,wifiState:'ok',reports:0,socReports:0,vdevReports:97,vdevs:[v],
        flowFirmwareReject:5,bridgeFirmwareReject:1};
	await poller();
	assert.match(line(),/已禁用/);
	assert.match(line(),/SoC 0 \/ VDEV 97/);
	assert.doesNotMatch(line(),/NEVER_LOG/);
	status.sampleMs+=8000; v.descFail=13633784; v.reports+=1;
	await poller();
	assert.match(line(),/13,633,784/);
	assert.match(line(),/710,912/);
	assert.match(line(),/分配失败增加，入队失败和丢弃未增/);
	assert.match(line(),/本次未新增规则拒绝/);
	status.sampleMs+=8000; v.reports++;
	await poller();
	assert.match(line(),/本次未新增失败/);
	status.sampleMs+=8000;v.reports++;v.txEnqueueFail++;status.nss.flowFirmwareReject++;
	status.nss.createAlloc={route:6,bridge:1,retried:1,recovered:1,enabled:true};
	await poller();
	assert.match(line(),/本次有规则未安装/);
	assert.match(line(),/恢复 1 次/);
	assert.match(line(),/入队失败、环满或丢弃增加/);
	status.sampleMs+=16000;v.descFail+=710912;
	await poller();
	assert.doesNotMatch(line(),/710,912/);
	status.nss.internalStats={requested:true,rc:0,response:0,error:0,short:2,lastLen:1107};
	status.sampleMs+=8000;
	await poller();
	assert.match(line(),/SoC 短消息 2/);
	assert.doesNotMatch(line(),/710,912/);
	status.sampleMs+=8000; v.descFail+=710912; v.txRcvd=0;
	await poller();
	assert.doesNotMatch(line(),/710,912/);
	status.nss.splitVdev=true; status.sampleMs+=8000; v.descFail+=710912;
	await poller();
	assert.match(line(),/重复的接口号/);
	assert.doesNotMatch(line(),/710,912/);
	for (const [reply, reason] of [[{},/未返回射频/],[null,/格式异常/],[{radio0:{interfaces:{}}},/格式异常/],
			[new Error('RPC error -32002'),/没有无线状态读取权限/],[6,/没有无线状态读取权限/],
			[new Error('timeout'),/无线 RPC 调用失败/]]) {
		radioReply=reply;
		await poller();
		assert.match(line(),reason);
		assert.match(line(),/phy1-ap0/);
		assert.match(line(),/仅发现接口/);
		assert.doesNotMatch(line(),/已选择 NSS · 共享路径/);
	}
	radioReply=radios;
	status.nss.wifiState='invalid';
	await poller();
	assert.match(line(),/wifili_rx 格式异常/);
	console.log('LuCI method whitelist, fallback, redaction, counters, gaps, resets and split slots PASS');
    assert.equal(tableCalls,0);await button.attrs.click();assert.equal(tableCalls,1);
	assert.match(line(),/硬件槽位 4 \/ 4,096/);
    status.sampleMs+=8000;status.cpu[0]=[0,200,90];status.fw4='software';status.cores=[];status.nss={running:0};status.ath11k=0;
	await poller();
	assert.match(line(),/80.0%/);
	assert.match(line(),/仅软件分载/);
	assert.doesNotMatch(line(),/已选择 NSS/);
	assert.match(line(),/硬件槽位 4 \/ 4,096/);
    failStatus=true;await poller();assert.match(line(),/采样失败/);
    assert.ok(!button.disabled && !once.disabled);
    auto.checked=false;auto.change();assert.ok(!poller);
    auto.checked=true;auto.change();auto.isConnected=false;await poller();assert.ok(!poller);
    assert.equal(tableCalls,1);
    console.log('PASS manual, opt-in, hidden, overlapping, retry, detach and independent PPE table');
})().catch(e=>{console.error(e.stack.slice(0,520));process.exit(1);});
