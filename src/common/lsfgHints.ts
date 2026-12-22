import {NativeModules} from 'react-native';
import type {ModelFiles} from './lsfgFiles';

export async function readModelFiles(): Promise<ModelFiles | undefined> {
  return NativeModules.FrameGenAssetModule?.getModelFiles?.().catch(
    () => undefined,
  );
}

export async function readLsfgHints() {
  const [hints, files] = await Promise.all([
    NativeModules.FrameGenStatsModule?.getPresetHints?.().catch(() => ({})),
    readModelFiles(),
  ]);
  return {...hints, files};
}
