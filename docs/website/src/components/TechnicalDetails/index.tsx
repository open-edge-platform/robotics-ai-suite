import { IndexModelDetails } from "@site/src/data/models/utils";
import compatibility from "@site/static/models/compatibility.json";
import styles from "./styles.module.css";
import Link from "../Link";

type TechnicalDetailsProps = {
  model: IndexModelDetails;
};

type Fact = { label: string; value: string | undefined; link?: string };

const compatibilityByModel: Record<string, Record<string, string[]>> =
  compatibility;

export const TechnicalDetails = ({ model }: TechnicalDetailsProps) => {
  const supportedAccelerators = Object.entries(compatibilityByModel[model.id] ?? {})
    .filter(([, devices]) => devices.length > 0)
    .map(([platform, devices]) => `${platform}: ${devices.join(", ")}`)
    .join("; ");
  const allFacts: Fact[] = [
    { label: "License", value: model.license, link: model.licenseLink },
    { label: "Supported accelerators", value: supportedAccelerators || undefined },
    { label: "Size", value: "" },
    { label: "Release date", value: "" },
    { label: "Datasets", value: "" },
  ];
  const facts = allFacts.filter((fact) => Boolean(fact.value));

  if (facts.length === 0) {
    return null;
  }

  return (
    <>
      <h3 className={styles.title}>Technical Details</h3>

      <div className={styles.facts}>
        {facts.map((fact) => (
          <div key={fact.label} className={styles.factRow}>
            <div className={styles.factLabel}>{fact.label}</div>
            {fact.link ? (
              <div className={styles.factValue}>
                <Link
                  label={String(fact.value)}
                  href={fact.link}
                  className={styles.linkButton}
                />
              </div>
            ) : (
              <div className={styles.factValue}>{fact.value}</div>
            )}
          </div>
        ))}
      </div>
    </>
  );
};
