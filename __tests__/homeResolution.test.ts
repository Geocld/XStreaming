import {expect, jest, test} from '@jest/globals';
import ControlChannel from '../src/webrtc/Channel/Control';

function start(homeResolution?: number) {
  const messages: any[] = [];
  const control = new ControlChannel('control', {
    homeResolution,
    getChannel: () => ({readyState: 'open'}),
    _inputDriver: {start: jest.fn()},
  });
  control.send = (message: string) => {
    messages.push(JSON.parse(message));
    return true;
  };
  control.start();
  control.destroy();
  return messages;
}

test.each([
  [720, 1280, 720],
  [1080, 1920, 1080],
  [1081, 1920, 1080],
  [1440, 2560, 1440],
])('request home stream mode %i after authorization', (mode, width, height) => {
  const messages = start(mode);
  expect(messages[0].message).toBe('authorizationRequest');
  expect(messages[1]).toEqual({
    message: 'VideoPreference',
    type: 'VideoPreference',
    dimensions: {width, height},
    resolution: {width, height},
    maxFPS: 60,
  });
  expect(messages[2]).toEqual({
    message: 'userRequestedResolutionUpdate',
    resolutionAlias: String(height),
  });
  expect(messages[3].message).toBe('gamepadChanged');
});

test('leave cloud and unknown modes unchanged', () => {
  for (const mode of [undefined, 0, 999]) {
    expect(start(mode).map(m => m.message)).toEqual([
      'authorizationRequest',
      'gamepadChanged',
      'gamepadChanged',
    ]);
  }
});
