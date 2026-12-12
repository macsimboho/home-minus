/* USB storage, paired Bluetooth audio devices, and webOS notifications monitor for Home+. */
'use strict';

module.exports = function createTvStatus({ luna, log }) {
  async function listUsb() {
    const r = await luna('luna://com.webos.service.attachedstoragemanager/listDevices', {}).catch(() => null);
    const devs = (r && Array.isArray(r.devices)) ? r.devices : [];
    return devs.filter((d) => {
      const id = String((d && d.deviceId) || '');
      const tp = String((d && d.deviceType) || '').toLowerCase();
      if (!id || id.indexOf('INTERNAL_STORAGE_') === 0) return false;
      if (tp.indexOf('internal') === 0) return false;
      return true;
    }).map((d) => ({
      id: String(d.deviceId || ''),
      name: String(d.deviceName || d.deviceId || 'USB'),
      uri: String(d.deviceUri || ''),
      type: String(d.deviceType || 'usb')
    }));
  }

  async function listBt() {
    const r = await luna('luna://com.webos.service.bluetooth2/device/getStatus', {}).catch(() => null);
    const devs = (r && Array.isArray(r.devices)) ? r.devices : [];
    return devs.filter((d) => {
      if (!d || !d.address) return false;
      const name = String(d.name || '');
      const type = String(d.typeOfDevice || '').toLowerCase();
      // Skip Magic Remote BLE entries (LGE MR*) so only audio / peripherals show
      if (type === 'ble' && /^LGE\s+MR/i.test(name)) return false;
      return !!d.paired;
    }).map((d) => {
      const prof = Array.isArray(d.connectedProfiles) ? d.connectedProfiles : [];
      return {
        name: String(d.name || d.address),
        address: String(d.address),
        connected: prof.length > 0,
        profiles: prof
      };
    });
  }

  async function listNotifications() {
    const r = await luna('luna://com.webos.notification/getNotification', {}).catch(() => null);
    const raw = r && (r.notifications || r.alerts || r.list);
    const arr = Array.isArray(raw) ? raw : [];
    return arr.slice(0, 12).map((n) => ({
      id: String((n && (n.notifId || n.id)) || ''),
      title: String((n && (n.title || n.sourceId || n.appId)) || ''),
      message: String((n && (n.message || n.body)) || '')
    })).filter((x) => x.title || x.message);
  }

  async function summary() {
    const [usb, bt, notifications] = await Promise.all([listUsb(), listBt(), listNotifications()]);
    const btConnected = bt.filter((d) => d.connected);
    return {
      returnValue: true,
      usb,
      bt,
      btConnected,
      notifCount: notifications.length,
      notifications
    };
  }

  async function connectBt(address, connect) {
    const addr = String(address || '').trim();
    if (!addr) throw new Error('Bluetooth device address is required');
    const method = connect ? 'luna://com.webos.service.bluetooth2/a2dp/connect' : 'luna://com.webos.service.bluetooth2/a2dp/disconnect';
    const r = await luna(method, { address: addr }).catch((e) => ({ returnValue: false, errorText: e.message }));
    log('tvstatus bt:', connect ? 'connect' : 'disconnect', addr, r && r.returnValue !== false ? 'ok' : (r && r.errorText) || 'failed');
    return { returnValue: !r || r.returnValue !== false, errorText: (r && r.errorText) || '' };
  }

  return { summary, connectBt };
};
