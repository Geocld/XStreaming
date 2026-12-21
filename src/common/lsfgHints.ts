import {NativeModules} from 'react-native';

export async function readLsfgHints() {
  const {FrameGenStatsModule, FrameGenAssetModule} = NativeModules;
  const [hints, imported] = await Promise.all([
    FrameGenStatsModule?.getPresetHints?.().catch(() => ({})),
    FrameGenAssetModule?.getImportedDllName?.().catch(() => ''),
  ]);
  return {...hints, imported};
}
