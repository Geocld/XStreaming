import React from 'react';
import {Image, StyleSheet, View} from 'react-native';
import {Icon, useTheme} from 'react-native-paper';

function ImageSources({uris, icon}: {uris: string[]; icon?: string}) {
  const {colors} = useTheme();
  const [index, setIndex] = React.useState(0);
  const uri = uris[index];

  return (
    <View
      style={[styles.image, {backgroundColor: colors.secondaryContainer}]}
      pointerEvents="none">
      {icon && (
        <Icon source={icon} color={colors.onSecondaryContainer} size={24} />
      )}
      {uri && (
        <Image
          key={uri}
          accessible={false}
          source={{uri}}
          style={StyleSheet.absoluteFill}
          resizeMode="cover"
          onError={() => setIndex(index + 1)}
        />
      )}
    </View>
  );
}

export default function AchievementImage({
  uris,
  icon,
  revision = 0,
}: {
  uris: string[];
  icon?: string;
  revision?: number;
}) {
  return (
    <ImageSources
      key={JSON.stringify([revision, uris])}
      uris={uris}
      icon={icon}
    />
  );
}

const styles = StyleSheet.create({
  image: {
    ...StyleSheet.absoluteFillObject,
    justifyContent: 'center',
    alignItems: 'center',
    overflow: 'hidden',
  },
});
