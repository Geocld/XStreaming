import React from 'react';
import {Button, Menu} from 'react-native-paper';

export default function AchievementMenu<Value extends string>({
  label,
  options,
  value,
  onChange,
}: {
  label: string;
  options: ReadonlyArray<readonly [Value, string]>;
  value: Value;
  onChange: (value: Value) => void;
}) {
  const [open, setOpen] = React.useState(false);
  return (
    <Menu
      visible={open}
      onDismiss={() => setOpen(false)}
      anchor={
        <Button
          icon="chevron-down"
          compact
          mode="outlined"
          onPress={() => setOpen(true)}
          accessibilityLabel={label}>
          {options.find(([option]) => option === value)?.[1] ?? label}
        </Button>
      }>
      {options.map(([option, title]) => (
        <Menu.Item
          key={option}
          title={title}
          leadingIcon={value === option ? 'check' : undefined}
          onPress={() => {
            onChange(option);
            setOpen(false);
          }}
        />
      ))}
    </Menu>
  );
}
