// Readable names for the devices the engine lists: "Speakers (Realtek) · Speakers · Built-in".

import { t } from './i18n.js';
import { describeDevice } from './analyze.js';

export const kindLabel = (k) => (k && k !== 'other' && k !== 'handset' && k !== 'program' ? t('ui.kind.' + (k === 'spdif' || k === 'display' ? 'digital' : k)) : '');
export const busLabel = (b) => (b === 'usb' ? 'USB' : b === 'bluetooth' ? 'Bluetooth' : b === 'hdmi' ? 'HDMI' : b === 'onboard' ? t('ui.kind.onboard') : '');
export const deviceLabel = (d) => describeDevice(d, kindLabel, busLabel);
