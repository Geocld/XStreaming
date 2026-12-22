import React from 'react';
import {ScrollView, StyleSheet, View} from 'react-native';
import {Button, Card, Text, useTheme} from 'react-native-paper';
import {useTranslation} from 'react-i18next';
import {useGamepadNavigation} from '../utils/useGamepadNavigation';

function LsfgDllGuideScreen({navigation}: any) {
  const {t} = useTranslation();
  const theme = useTheme();
  const steps = [
    {
      title: t('LsfgDllGuideVersionTitle'),
      body: t('LsfgDllGuideVersionBody'),
    },
    {
      title: t('LsfgDllGuideFolderTitle'),
      body: t('LsfgDllGuideFolderBody'),
    },
    {
      title: t('LsfgDllGuideCopyTitle'),
      body: t('LsfgDllGuideCopyBody'),
    },
    {
      title: t('LsfgDllGuideImportTitle'),
      body: t('LsfgDllGuideImportBody'),
    },
  ];

  useGamepadNavigation({
    onBack: () => navigation.goBack(),
  });

  return (
    <ScrollView
      style={styles.container}
      contentContainerStyle={styles.contentContainer}>
      <Card
        style={[
          styles.introCard,
          {backgroundColor: theme.colors.primaryContainer},
        ]}>
        <Card.Content>
          <Text
            variant="titleMedium"
            style={{color: theme.colors.onPrimaryContainer}}>
            {t('LsfgDllGuideIntroTitle')}
          </Text>
          <Text
            style={[
              styles.introText,
              {color: theme.colors.onPrimaryContainer},
            ]}>
            {t('LsfgDllGuideIntroBody')}
          </Text>
        </Card.Content>
      </Card>

      <View style={styles.steps}>
        {steps.map((step, index) => (
          <View key={step.title} style={styles.stepRow}>
            <View
              style={[
                styles.stepNumber,
                {backgroundColor: theme.colors.primary},
              ]}>
              <Text style={styles.stepNumberText}>{index + 1}</Text>
            </View>
            <View style={styles.stepContent}>
              <Text variant="titleSmall" style={styles.stepTitle}>
                {step.title}
              </Text>
              <Text style={styles.stepBody}>{step.body}</Text>
            </View>
          </View>
        ))}
      </View>

      <Card style={styles.noticeCard}>
        <Card.Content>
          <Text variant="titleSmall">{t('LsfgDllGuideCheckTitle')}</Text>
          <Text style={styles.noticeText}>{t('LsfgDllGuideCheckBody')}</Text>
        </Card.Content>
      </Card>

      <Button
        mode="contained"
        style={styles.backButton}
        onPress={() => navigation.goBack()}>
        {t('LsfgDllGuideBack')}
      </Button>
    </ScrollView>
  );
}

const styles = StyleSheet.create({
  container: {
    flex: 1,
  },
  contentContainer: {
    padding: 16,
    paddingBottom: 36,
  },
  introCard: {
    marginBottom: 20,
  },
  introText: {
    marginTop: 8,
    lineHeight: 20,
  },
  steps: {
    gap: 18,
  },
  stepRow: {
    flexDirection: 'row',
    alignItems: 'flex-start',
  },
  stepNumber: {
    width: 28,
    height: 28,
    borderRadius: 14,
    alignItems: 'center',
    justifyContent: 'center',
    marginRight: 12,
  },
  stepNumberText: {
    color: '#FFFFFF',
    fontWeight: '700',
  },
  stepContent: {
    flex: 1,
    paddingTop: 3,
  },
  stepTitle: {
    fontWeight: '700',
    marginBottom: 5,
  },
  stepBody: {
    lineHeight: 20,
    opacity: 0.82,
  },
  noticeCard: {
    marginTop: 22,
  },
  noticeText: {
    marginTop: 7,
    lineHeight: 20,
  },
  backButton: {
    marginTop: 20,
  },
});

export default LsfgDllGuideScreen;
