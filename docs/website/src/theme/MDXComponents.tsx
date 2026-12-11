import MDXComponents from "@theme-original/MDXComponents";
import Tabs from "@theme/Tabs";
import TabItem from "@theme/TabItem";
import AiActions from "@site/src/components/AiActions";
import { Grid, GridCard, Badge } from "@site/src/components/SphinxCompat";

// Registering components globally lets migrated docs and remark plugins use
// them without per-file imports.
export default {
  ...MDXComponents,
  AiActions,
  Tabs,
  TabItem,
  Grid,
  GridCard,
  Badge,
};
