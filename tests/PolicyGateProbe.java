package keal.vm.guest;
/** Test process only. Original app_process otherwise enters its Binder loop
 * after Java main returns; explicit test exit happens only after all checks.
 * No production/bootstrap class is defined here. */
public final class PolicyGateProbe {
    public static void main(String[] args) {
        try {
            if(args.length!=1)throw new AssertionError("one exact shipped gate test name required");
            if(args[0].equals("InternalRoleQueryPolicyTest"))InternalRoleQueryPolicyTest.main(new String[0]);
            else if(args[0].equals("SettingsSelfReadPolicyTest"))SettingsSelfReadPolicyTest.main(new String[0]);
            else if(args[0].equals("ExtendedRoleQueryPolicyTest"))ExtendedRoleQueryPolicyTest.main(new String[0]);
            else if(args[0].equals("RollbackSelfReadPolicyTest"))RollbackSelfReadPolicyTest.main(new String[0]);
            else if(args[0].equals("AllowlistUserReadPolicyTest"))AllowlistUserReadPolicyTest.main(new String[0]);
            else if(args[0].equals("ProviderMetadataPolicyTest"))ProviderMetadataPolicyTest.main(new String[0]);
            else if(args[0].equals("ProviderUserReadPolicyTest"))ProviderUserReadPolicyTest.main(new String[0]);
            else if(args[0].equals("ProviderOnCreateReadPolicyTest"))ProviderOnCreateReadPolicyTest.main(new String[0]);
            else if(args[0].equals("ProviderAndroidIdReadPolicyTest"))ProviderAndroidIdReadPolicyTest.main(new String[0]);
            else if(args[0].equals("ProviderEnsureSettingsReadPolicyTest"))ProviderEnsureSettingsReadPolicyTest.main(new String[0]);
            else if(args[0].equals("ProviderSsaidReadPolicyTest"))ProviderSsaidReadPolicyTest.main(new String[0]);
            else if(args[0].equals("ProviderRestrictionsPolicyTest"))ProviderRestrictionsPolicyTest.main(new String[0]);
            else if(args[0].equals("CoreAttributionCheckPackagePolicyTest"))CoreAttributionCheckPackagePolicyTest.main(new String[0]);
            else if(args[0].equals("DropBoxAttributionPolicyTest"))DropBoxAttributionPolicyTest.main(new String[0]);
            else if(args[0].equals("RoleControllerReadPolicyTest"))RoleControllerReadPolicyTest.main(new String[0]);
            else if(args[0].equals("RoleControllerServiceQueryPolicyTest"))RoleControllerServiceQueryPolicyTest.main(new String[0]);
            else throw new AssertionError("unexpected gate test");
            System.out.println("EXACT_APK_POLICY_PROBE_COMPLETE runtime_gate_source=shipped_bootstrap normal_AndroidRuntime_Binder_loop_not_entered=yes");
            System.out.flush();System.err.flush();System.exit(0);
        } catch(Throwable error) {error.printStackTrace(System.err);System.err.flush();System.exit(71);}
    }
}
